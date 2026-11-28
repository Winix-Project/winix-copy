// SPDX-License-Identifier: GPL-3.0-or-later
#include "window.h"
#include "colors.h"
#include <QApplication>
#include <QCache>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <cstdio>
#include <unistd.h>
#include "operationlog.h"
#include "logoutbox.h"
#include "joblog.h"
#include "logsettings.h"
#include "logprotocol.h"
#include "configfile.h"
#include <map>

static QJsonObject captureStatus() {
    QString base=qEnvironmentVariable("WINIXEXPLORER_DESKTOP_STATE_HOME");
    if(!QDir::isAbsolutePath(base))base=qEnvironmentVariable("XDG_STATE_HOME");
    if(!QDir::isAbsolutePath(base))base=QDir::homePath()+"/.local/state";
    QFile file(base+"/winixcopy/capture-status.json");
    if(!file.open(QIODevice::ReadOnly)||file.size()>65536)return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

static constexpr auto service="org.winix.Copy";
static constexpr auto iface="org.winix.Copy1";
class WinixCopy : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.winix.Copy1")
public:
    explicit WinixCopy() : window([this](auto token,auto action){Control(token,action);},[this](bool enabled){SetEnabled(enabled);}) {
        bridgeWatch.setConnection(QDBusConnection::sessionBus());
        bridgeWatch.setWatchedServices({"org.winix.CopyPlasmaBridge"}); bridgeWatch.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
        bridgeOwner=QDBusConnection::sessionBus().interface()->serviceOwner("org.winix.CopyPlasmaBridge").value();
        connect(&bridgeWatch,&QDBusServiceWatcher::serviceOwnerChanged,this,[this](const QString &,const QString &,const QString &owner){bridgeOwner=owner;clearJobs();refresh();});
        serverWatch.setConnection(QDBusConnection::sessionBus());serverWatch.setWatchedServices({"org.kde.JobViewServer"});serverWatch.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
        serverOwner=QDBusConnection::sessionBus().interface()->serviceOwner("org.kde.JobViewServer").value();
        connect(&serverWatch,&QDBusServiceWatcher::serviceOwnerChanged,this,[this]{syncServerOwner();});
        refresh();
        cleanupTimer.setInterval(60 * 1000);
        connect(&cleanupTimer, &QTimer::timeout, this, &WinixCopy::cleanLogs);
        connect(&cleanupProcess, &QProcess::finished, this, [this](int, QProcess::ExitStatus status) {
            const auto report = QJsonDocument::fromJson(cleanupProcess.readAllStandardOutput());
            lastCleanup = report.isObject() ? report.object() : QJsonObject{{"error", "Log cleanup did not complete."}};
            if (status != QProcess::NormalExit || !lastCleanup.value("errors").toArray().isEmpty() || lastCleanup.contains("error"))
                qWarning("Winix Copy log cleanup: %s", QJsonDocument(lastCleanup).toJson(QJsonDocument::Compact).constData());
            if (cleanupRequested) { cleanupRequested = false; QTimer::singleShot(0, this, &WinixCopy::cleanLogs); }
        });
        connect(&cleanupProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) { lastCleanup = {{"error", cleanupProcess.errorString()}}; });
        cleanupTimer.start();
        QTimer::singleShot(0, this, &WinixCopy::cleanLogs);
    }
    ProgressWindow window;
    void refresh() {
        WinixCopyConfig::Snapshot s(configPath());enabled=s.value("Integration/Enabled",false).toBool();
        const bool connected=QDBusConnection::sessionBus().interface()->isServiceRegistered("org.winix.CopyPlasmaBridge").value();
        window.setIntegrationState(enabled,connected);
    }
    static QString configPath() {return WinixCopyLog::configPath();}
public Q_SLOTS:
    int Ping() {return enabled?1:0;}
    int PresentationProtocol(){return enabled?3:0;}
    int ResumePresentation(int liveJobs) {
        if(!enabled||!trustedBridge()||liveJobs<0||liveJobs>128)return 0;
        const bool returning=nativeFallback;
        nativeFallback=false;
        if(returning&&liveJobs==0&&!window.cards.isEmpty())window.reveal(false);
        return 3;
    }
    bool ConfigureWindow(const QString &json) {
        const auto document=QJsonDocument::fromJson(json.toUtf8());
        if(!document.isObject())return false;
        const auto values=document.object();
        if(values.isEmpty() || (!values.contains("autoClose") && !values.contains("windowsStyleTitleBar")))return false;
        for(auto it=values.begin();it!=values.end();++it)
            if((it.key()!="autoClose" && it.key()!="windowsStyleTitleBar") || !it.value().isBool())return false;
        if(calledFromDBus() && QDBusConnection::sessionBus().interface()->serviceUid(message().service()).value()!=uint(getuid()))return false;
        QVariantMap settings;
        if(values.contains("autoClose"))settings.insert("Window/AutoClose",values.value("autoClose").toBool());
        if(values.contains("windowsStyleTitleBar"))settings.insert("Window/WindowsStyleTitleBar",values.value("windowsStyleTitleBar").toBool());
        if(!WinixCopyConfig::update(configPath(),settings))return false;
        window.refreshWindowPreferences();
        Q_EMIT ConfigurationChanged();
        return true;
    }
    // The old ConfigureWindow slot predates title-bar preferences and silently
    // ignored unknown fields. New clients require this explicit protocol instead.
    bool ConfigureWindowV2(const QString &json) { return ConfigureWindow(json); }
    bool ConfigureLogs(const QString &json) {
        const auto document = QJsonDocument::fromJson(json.toUtf8());
        if (!document.isObject()) return false;
        const auto data = document.object();
        if (!data.value("enabled").isBool() || !data.value("directory").isString() || !data.value("autoDelete").isBool()) return false;
        const bool hasUnits = data.contains("retentionValue") || data.contains("retentionUnit");
        const auto number = data.value(hasUnits ? "retentionValue" : "retentionDays");
        if (!number.isDouble() || number.toDouble() != number.toInt()
            || (hasUnits && (!data.value("retentionUnit").isString() || data.contains("retentionDays")))) return false;
        if (calledFromDBus() && QDBusConnection::sessionBus().interface()->serviceUid(message().service()).value() != uint(getuid())) return false;
        cleanupRequested = cleanupProcess.state() != QProcess::NotRunning;
        auto value = WinixCopyLog::settings();
        value.enabled = data["enabled"].toBool(); value.directory = data["directory"].toString();
        value.cleanupEnabled = data["autoDelete"].toBool(); value.retentionValue = number.toInt();
        value.retentionUnit = hasUnits ? data["retentionUnit"].toString() : QStringLiteral("days");
        QString error;
        if (!WinixCopyLog::saveSettings(value, &error)) { qWarning("%s", qPrintable(error)); return false; }
        Q_EMIT ConfigurationChanged();
        QTimer::singleShot(0, this, &WinixCopy::cleanLogs);
        return true;
    }
    void Show() {if(!nativeFallback)window.reveal();}
    bool ActivateNewOperation(const QString &token,const QString &activationToken) {
        if(!enabled||nativeFallback||!trustedBridge()||activationToken.isEmpty()||activationToken.size()>8192)return false;
        const auto *card=window.cards.value(token,nullptr);
        if(!card||card->data["state"].toString()=="stopped")return false;
        window.reveal(true,activationToken);return true;
    }
    void Hide() {window.hide();}
    void ReleasePresentation(){
        if(!trustedBridge())return;
        // Keep the same cards, clocks, graph samples, controls and logs. A
        // communication failure changes presentation ownership, not job identity.
        nativeFallback=true;window.suspendPresentation();
    }
    void Close() {window.close();}
    bool BindLog(const QString &owner,const QString &view,const QString &path,const QString &error) {
        syncServerOwner();
        if(owner.isEmpty()||owner!=serverOwner||path.size()>8192||error.size()>4096)return false;
        if(calledFromDBus()&&QDBusConnection::sessionBus().interface()->serviceUid(message().service()).value()!=uint(getuid()))return false;
        static const QRegularExpression pattern(QStringLiteral("^/org/kde/notificationmanager/jobs/JobView_([0-9]+)$"));
        const auto match=pattern.match(view);if(!match.hasMatch())return false;
        if(!path.isEmpty()){
            const QFileInfo file(path);
            if(!WinixCopyLog::settings().directories.contains(file.absolutePath())||file.isSymLink()||file.ownerId()!=uint(getuid())||file.suffix()!="sqlite")return false;
        }
        const QString id=match.captured(1);
        bindings[id]=QJsonObject{{"logPath",path},{"logError",error}};
        QTimer::singleShot(10000,this,[this,id]{if(nativeFallback)return;for(auto it=window.cards.cbegin();it!=window.cards.cend();++it)if(it.key().section(':',-1)==id)return;bindings.remove(id);});
        for(auto it=window.cards.cbegin();it!=window.cards.cend();++it)if(it.key().section(':',-1)==id){auto data=it.value()->data;applyBinding(it.key(),data);recordJob(it.key(),data);window.updateJob(it.key(),data);if(nativeFallback)it.value()->suspendReporting();}
        return true;
    }
    void LoggingFailure(const QString &path,const QString &message) {
        if(message.size()>4096||path.size()>8192)return;
        if(calledFromDBus()&&QDBusConnection::sessionBus().interface()->serviceUid(this->message().service()).value()!=uint(getuid()))return;
        if(!path.isEmpty()&&!WinixCopyLog::settings().directories.contains(QFileInfo(path).absolutePath()))return;
        window.loggingFailure(path,message);
    }
    bool SaveScreenshot(const QString &path) {return QFileInfo(path).isAbsolute() && path.endsWith(".png") && window.grab().save(path);}
    bool SetEnabled(bool value) {
        if(!WinixCopyConfig::update(configPath(),{{"Integration/Enabled",value}}))return false;
        nativeFallback=false;refresh();if(!value)clearJobs();Q_EMIT ConfigurationChanged();return true;
    }
    bool Update(const QString &token,const QString &json) {
        if(!enabled||token.size()>256||json.size()>65536||!trustedBridge()) return false;
        QJsonParseError error; auto doc=QJsonDocument::fromJson(json.toUtf8(),&error);
        if(error.error!=QJsonParseError::NoError||!doc.isObject()) return false;
        auto d=doc.object();applyBinding(token,d); const auto state=d["state"].toString();
        if(state!="running"&&state!="paused"&&state!="stopped") return false;
        // During fallback, terminal observations may finish a retained card;
        // never create history for an operation that was not presented here.
        if(nativeFallback&&state=="stopped"&&!window.cards.contains(token))return true;
        if(cancelledJobs.contains(token))return true;
        if(!window.cards.contains(token)&&window.cards.size()>=128) {
            // Retained results must never consume the last presentation slot
            // and hide a new live operation behind the existing safety bound.
            QString completed;
            for(auto it=window.cards.cbegin();it!=window.cards.cend();++it)if(it.value()->data["state"].toString()=="stopped") {
                completed=it.key();if(!it.value()->logsVisible())break;
            }
            if(!completed.isEmpty())window.removeJob(completed);
            if(window.cards.size()>=128)return false;
        }
        if(state!="stopped")nativeFallback=false;
        const auto old=window.cards.value(token,nullptr);
        const bool returning=old&&old->reportingSuspended();
        const bool newlyFinished=state=="stopped"&&(!old||old->data["state"].toString()!="stopped");
        recordJob(token,d);
        if(state=="stopped"){
            const bool requested=cancelRequests.remove(token);
            // KDE also removes cancellations initiated in the source app.
            // Preserve its actual result before dismissing the progress card.
            if(d["error"].toInt()==1||(requested&&d["error"].toInt()==0)){
                finishCancellation(token);return true;
            }
        }
        window.updateJob(token,d);
        if(returning&&state!="stopped"&&!nativeFallback)window.reveal();
        if(newlyFinished&&d["error"].toInt()!=0&&!nativeFallback) {window.reveal(false);QApplication::alert(&window);}
        if(newlyFinished&&d["error"].toInt()==0) QTimer::singleShot(2500,this,[this,token]{window.expireJob(token);operationLogs.erase(token);bindings.remove(token.section(':',-1));});
        return true;
    }
    void Remove(const QString &token) {
        if(!trustedBridge()) return;
        bindings.remove(token.section(':',-1));
        // Plasma may remove a cancelled job before its final snapshot is sent.
        // Pair that removal with our request instead of inventing a reporting error.
        if(cancelRequests.contains(token)){finishCancellation(token);return;}
        operationLogs.erase(token);
        if(auto *card=window.cards.value(token)) {
            if(card->data["state"].toString()!="stopped") {
                auto d=card->data;d["state"]="stopped";d["error"]=-1;d["body"]=tr("Progress reporting ended. Check the originating application for the result.");window.updateJob(token,d);
            }
        }
    }
    bool Control(const QString &token,const QString &action) {
        auto *card=window.cards.value(token,nullptr);if(!enabled||nativeFallback||!card) return false;
        if(card->data["state"].toString()=="stopped"||cancelRequests.contains(token))return false;
        if(action!="pause"&&action!="resume"&&action!="cancel") return false;
        if(action=="cancel"&&!card->data["killable"].toBool()) return false;
        if(action!="cancel"&&!card->data["suspendable"].toBool()) return false;
        if(action=="cancel"){
            cancelRequests.insert(token);
            auto found=operationLogs.find(token);if(found!=operationLogs.end())found->second->requestCancel();
        }
        Q_EMIT Command(token,action);return true;
    }
    QString Status() {
        QJsonArray jobs;for(auto it=window.cards.cbegin();it!=window.cards.cend();++it) {auto d=it.value()->data;d["token"]=it.key();d["presentation"]=it.value()->presentation();jobs.append(d);}
        QJsonObject result{{"enabled",enabled},{"presentationProtocolVersion",3},{"nativeFallback",nativeFallback},{"visible",window.isVisible()},{"jobs",jobs},{"pid",QCoreApplication::applicationPid()},
            {"width",window.width()},{"height",window.height()},{"devicePixelRatio",window.devicePixelRatioF()},{"autoClose",window.autoCloseEnabled()},
            {"windowPreferencesVersion",2},{"windowsStyleTitleBar",window.usesWinixStyleTitleBar()},
            {"frameless",window.windowFlags().testFlag(Qt::FramelessWindowHint)},{"windowConfigPath",configPath()},
            {"logs",window.logPresentation()},{"maximized",window.isMaximized()},{"cleanup",lastCleanup},
            {"capture",captureStatus()},{"desktopFileName",QGuiApplication::desktopFileName()},{"windowIcon",window.windowIcon().name()},{"windowTitle",window.windowTitle()}};
        return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
    }
Q_SIGNALS:
    void Command(const QString &token,const QString &action);
    void ConfigurationChanged();
private:
    void syncServerOwner() {
        // BindLog can precede delivery of the owner's queued change signal.
        // Resolve current ownership once and do not erase a fresh binding when
        // that same notification is delivered afterwards.
        const QString current=QDBusConnection::sessionBus().interface()->serviceOwner("org.kde.JobViewServer").value();
        if(current==serverOwner)return;
        const bool replacing=!serverOwner.isEmpty();
        serverOwner=current;bindings.clear();
        if(replacing)clearJobs();
    }
    void cleanLogs() {
        if (!WinixCopyLog::settings().cleanupEnabled || cleanupProcess.state() != QProcess::NotRunning) return;
        QStringList arguments{"--cleanup"};
        for (const auto *card : window.cards) {
            const auto path = card->data.value("logPath").toString();
            if (!path.isEmpty()) arguments << path;
        }
        cleanupProcess.start(WinixCopyLog::Protocol::executable(), arguments);
        cleanupProcess.closeWriteChannel();
    }
    QTimer cleanupTimer;
    QProcess cleanupProcess;
    QJsonObject lastCleanup;
    bool cleanupRequested = false;
    void clearJobs(){cancelRequests.clear();cancelledJobs.clear();operationLogs.clear();window.clearJobs();}
    void finishCancellation(const QString &token){
        cancelRequests.remove(token);
        // Bound recent terminal identities so queued snapshots cannot reopen them.
        cancelledJobs.insert(token,new bool(true));
        window.removeJob(token);operationLogs.erase(token);bindings.remove(token.section(':',-1));
    }
    void recordJob(const QString &token,QJsonObject &data){
        for(auto it=operationLogs.begin();it!=operationLogs.end();)if(it->first!=token&&!window.cards.contains(it->first))it=operationLogs.erase(it);else ++it;
        if(!data.value("logPath").toString().isEmpty()){
            auto found=operationLogs.find(token);if(found!=operationLogs.end()){found->second->supersede();operationLogs.erase(found);}return;
        }
        const auto *card = window.cards.value(token, nullptr);
        const bool alreadyDisabled = card && card->data.value("logDisabled").toBool();
        if (alreadyDisabled || (!operationLogs.contains(token) && !WinixCopyLog::settings().enabled)) {
            data["logDisabled"] = true; return;
        }
        auto &log=operationLogs[token];if(!log)log=std::make_unique<JobLog>(data.value("summary").toString());
        log->update(data);data["logPath"]=log->path();data["logError"]=log->error();
        const auto capture=captureStatus();
        if(data["logError"].toString().isEmpty()&&capture["state"]=="unavailable")
            data["logError"]=tr("A compatible prebuilt logging component is unavailable. Update Winix Copy for detailed file logs. This operation has an overall record.");
    }
    std::map<QString,std::unique_ptr<JobLog>> operationLogs;
    QSet<QString> cancelRequests;
    QCache<QString,bool> cancelledJobs{256};
    void applyBinding(const QString &token,QJsonObject &data){
        data.remove("logPath");data.remove("logError");
        const auto binding=bindings.value(token.section(':',-1));
        if(!binding.isEmpty()){data["logPath"]=binding["logPath"];data["logError"]=binding["logError"];}
    }
    bool trustedBridge() {
        if(!calledFromDBus()) return true;
        return !bridgeOwner.isEmpty()&&bridgeOwner==message().service();
    }
    bool enabled=false;
    bool nativeFallback=false;
    QString bridgeOwner,serverOwner;
    QMap<QString,QJsonObject> bindings;
    QDBusServiceWatcher bridgeWatch,serverWatch;
};
int main(int argc,char **argv) {
    QApplication app(argc,argv);app.setApplicationName("winix-copy");app.setOrganizationName("Winix");app.setApplicationVersion(QStringLiteral(WINIXCOPY_DISPLAY_VERSION));app.setQuitOnLastWindowClosed(false);
    WinixExplorer::Colors::initialize();
    configureWinixCopyFont();
    QCommandLineParser p;p.setApplicationDescription("Winix Copy — KDE file operation progress viewer");p.addHelpOption();p.addVersionOption();
    for(auto name:{"background","enable","disable","status","demo"}) p.addOption(QCommandLineOption(name,QString("%1 Winix Copy").arg(name)));
    p.addOption(QCommandLineOption("configure-logs", "Save log preferences as a JSON object.", "json"));
    p.addOption(QCommandLineOption("configure-window", "Save progress window preferences as a JSON object.", "json"));
    p.addOption(QCommandLineOption("standalone","Use Winix Copy's own taskbar identity instead of Winix Explorer (at viewer startup)."));
    p.addOption(QCommandLineOption("screenshot","Save the displayed window to a PNG.","path"));
    p.addOption(QCommandLineOption("control","Control an operation: token,action.","token,action"));p.process(app);
    const int actions=int(p.isSet("enable"))+int(p.isSet("disable"))+int(p.isSet("status"))
        +int(p.isSet("control"))+int(p.isSet("screenshot"));
    if(actions>1){std::fprintf(stderr,"Choose only one of --enable, --disable, --status, --control or --screenshot.\n");return 2;}
    if(p.isSet("screenshot")&&!p.value("screenshot").endsWith(".png")){
        std::fprintf(stderr,"The screenshot path must end with .png.\n");return 2;
    }
    // Window identity is independent of the executable, configuration and D-Bus API.
    // Qt publishes this as the Wayland app_id and X11 desktop-file property.
    const QString hostDesktop=QStringLiteral("org.winix.Explorer");
    const bool integrated=!p.isSet("standalone")&&!QStandardPaths::locate(QStandardPaths::GenericDataLocation,
        "applications/"+hostDesktop+".desktop").isEmpty();
    app.setDesktopFileName(integrated?hostDesktop:QStringLiteral("org.winix.Copy"));
    app.setWindowIcon(QIcon::fromTheme(app.desktopFileName(),QIcon::fromTheme("edit-copy")));
    auto bus=QDBusConnection::sessionBus();if(!bus.isConnected()) {std::fprintf(stderr,"Winix Copy requires a user D-Bus session.\n");return 1;}
    // Integration installation is explicit; a checkbox only selects the installed viewer.
    if(p.isSet("enable")) {
        auto script=QCoreApplication::applicationDirPath()+"/winix-copy-integration";
        if(!QFileInfo::exists(script)||QProcess::execute(script,{"install"})!=0) {std::fprintf(stderr,"Install Winix Copy before enabling its Plasma integration.\n");return 1;}
    }
    if(p.isSet("disable")&&!bus.interface()->isServiceRegistered(service).value()) {
        if(!WinixCopyConfig::update(WinixCopy::configPath(),{{"Integration/Enabled",false}}))return 1;
        if (p.isSet("configure-window")) { WinixCopy preferences; if(!preferences.ConfigureWindow(p.value("configure-window")))return 1; }
        if (p.isSet("configure-logs")) { WinixCopy preferences; return preferences.ConfigureLogs(p.value("configure-logs")) ? 0 : 1; }
        return 0;
    }
    if(p.isSet("enable")&&!bus.interface()->isServiceRegistered(service).value()) {
        auto activation=QDBusMessage::createMethodCall("org.freedesktop.DBus","/org/freedesktop/DBus","org.freedesktop.DBus","StartServiceByName");
        activation << QString(service) << quint32(0);
        auto reply=bus.call(activation,QDBus::Block,5000);
        if(reply.type()==QDBusMessage::ErrorMessage) {std::fprintf(stderr,"%s\n",qPrintable(reply.errorMessage()));return 1;}
    }
    if(bus.interface()->isServiceRegistered(service).value()) {
        auto call=[&](const QString &method,const QList<QVariant> &args=QList<QVariant>()) {
            auto m=QDBusMessage::createMethodCall(service,"/WinixCopy",iface,method);m.setArguments(args);
            // Atomic preference writes can exceed a short interactive deadline
            // on busy storage. Wait for their durable result instead of
            // reporting failure while the viewer is still saving the change.
            const bool savesPreferences=method==QLatin1String("SetEnabled") || method==QLatin1String("ConfigureLogs")
                || method==QLatin1String("ConfigureWindowV2");
            return bus.call(m,QDBus::Block,savesPreferences?30000:2500);
        };
        QDBusMessage reply;
        if(p.isSet("enable")||p.isSet("disable")) reply=call("SetEnabled",{p.isSet("enable")});
        else if(p.isSet("status")) reply=call("Status");
        else if(p.isSet("screenshot")) reply=call("SaveScreenshot",{QFileInfo(p.value("screenshot")).absoluteFilePath()});
        else if(p.isSet("control")) {auto args=p.value("control").split(',');if(args.size()!=2)return 2;reply=call("Control",{args[0],args[1]});}
        else if(!p.isSet("background")&&!p.isSet("configure-logs")&&!p.isSet("configure-window")) reply=call("Show");
        if(reply.type()==QDBusMessage::ErrorMessage) {std::fprintf(stderr,"%s\n",qPrintable(reply.errorMessage()));return 1;}
        if((p.isSet("enable")||p.isSet("disable")||p.isSet("control")||p.isSet("screenshot"))
            &&(reply.arguments().isEmpty()||!reply.arguments().first().toBool()))return 1;
        if(p.isSet("configure-window")) {
            reply=call("ConfigureWindowV2",{p.value("configure-window")});
            if(reply.type()==QDBusMessage::ErrorMessage && reply.errorName()==QLatin1String("org.freedesktop.DBus.Error.UnknownMethod")){
                std::fprintf(stderr,"The running Winix Copy is an older version and cannot apply these window preferences. "
                    "Restart the background Winix Copy service after current operations finish, then try again. No preference was saved.\n");
                return 1;
            }
            if(reply.type()==QDBusMessage::ErrorMessage || reply.arguments().isEmpty() || !reply.arguments().first().toBool()){
                std::fprintf(stderr,"Could not save window settings.\n");return 1;
            }
        }
        if (p.isSet("configure-logs")) {
            reply = call("ConfigureLogs", {p.value("configure-logs")});
            if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty() || !reply.arguments().first().toBool()) {
                std::fprintf(stderr, "Could not save log settings. Check the folder and retention period.\n"); return 1;
            }
        }
        if(p.isSet("status")&&!reply.arguments().isEmpty()) std::printf("%s\n",qPrintable(reply.arguments().first().toString()));
        return 0;
    }
    if ((p.isSet("configure-logs") || p.isSet("configure-window")) && !p.isSet("enable") && !p.isSet("disable")) {
        WinixCopy preferences;
        if(p.isSet("configure-window") && !preferences.ConfigureWindow(p.value("configure-window")))return 1;
        return !p.isSet("configure-logs") || preferences.ConfigureLogs(p.value("configure-logs")) ? 0 : 1;
    }
    if(p.isSet("status")||p.isSet("control")) {std::fprintf(stderr,"Winix Copy is not running.\n");return 1;}
    WinixCopyLog::Recovery::start();
    WinixCopy winixcopy;
    if(!bus.registerObject("/WinixCopy",&winixcopy,QDBusConnection::ExportAllSlots|QDBusConnection::ExportAllSignals)) return 1;
    if(!bus.registerService(service)) return 1;
    if(p.isSet("enable")||p.isSet("disable")) winixcopy.SetEnabled(p.isSet("enable"));
    if(p.isSet("configure-window") && !winixcopy.ConfigureWindow(p.value("configure-window")))return 1;
    if (p.isSet("configure-logs") && !winixcopy.ConfigureLogs(p.value("configure-logs"))) return 1;
    if(p.isSet("demo")) {
        winixcopy.window.setIntegrationState(true,true);
        QJsonObject data{{"application","Winix Explorer"},{"summary","Copying"},{"state","running"},{"percentage",42},{"processedBytes",420000000},{"totalBytes",1000000000},{"totalFiles",124},{"processedFiles",48},{"speed",32000000},{"value1","/home/example/Documents/IMG_2026_0418.jpg"},{"value2","/media/Backup/IMG_2026_0418.jpg"},{"suspendable",true},{"killable",true}};
        winixcopy.window.updateJob("demo",data);
    }
    if(!p.isSet("background")&&!p.isSet("disable")) winixcopy.window.reveal();
    if(p.isSet("screenshot")) QTimer::singleShot(1200,&app,[&]{app.exit(winixcopy.SaveScreenshot(QFileInfo(p.value("screenshot")).absoluteFilePath())?0:1);});
    return app.exec();
}
#include "main.moc"
