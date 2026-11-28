// SPDX-License-Identifier: GPL-3.0-or-later
#include "bridge.h"
#include "configfile.h"
#include <QQmlExtensionPlugin>
#include <qqml.h>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QDebug>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>
#include <KWaylandExtras>
#include <KWindowSystem>
#include <utility>

namespace { constexpr auto service = "org.winix.Copy"; constexpr auto iface = "org.winix.Copy1"; }
Bridge::Bridge(QObject *parent) : QObject(parent), m_prefix(QUuid::createUuid().toString(QUuid::WithoutBraces) + ":") {
    m_config = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/winixcopyrc";
    auto bus = QDBusConnection::sessionBus();
    if(KWindowSystem::isPlatformWayland())connect(KWaylandExtras::self(),&KWaylandExtras::xdgActivationTokenArrived,this,[this](int serial,const QString &token){
        if(m_activationKey.isEmpty()||quint32(serial)!=m_activationSerial)return;
        const auto key=std::exchange(m_activationKey,QString());
        if(m_active&&m_presented.contains(key)&&!token.isEmpty()){
            auto msg=QDBusMessage::createMethodCall(service,"/WinixCopy",iface,"ActivateNewOperation");
            msg<<m_prefix+key<<token;QDBusConnection::sessionBus().asyncCall(msg,1000);
        }
        QTimer::singleShot(0,this,&Bridge::requestActivation);
    });
    m_registered = bus.registerService("org.winix.CopyPlasmaBridge");
    bus.connect(service, "/WinixCopy", iface, "Command", this, SLOT(receiveCommand(QString,QString)));
    bus.connect(service, "/WinixCopy", iface, "ConfigurationChanged", this, SLOT(configurationChanged()));
    m_service.setConnection(bus);
    m_service.setWatchedServices({service});
    m_service.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    connect(&m_service, &QDBusServiceWatcher::serviceOwnerChanged, this, [this] {
        ++m_generation;
        m_deliveryFailed = false;
        m_retry.stop();
        setActive(false);
        refresh();
    });
    QDir().mkpath(QFileInfo(m_config).absolutePath());
    m_files.addPath(QFileInfo(m_config).absolutePath());
    connect(&m_files, &QFileSystemWatcher::directoryChanged, this, &Bridge::refresh);
    m_retry.setSingleShot(true);
    m_retry.setInterval(1500);
    connect(&m_retry, &QTimer::timeout, this, &Bridge::refresh);
    m_timer.setInterval(1500);
    connect(&m_timer, &QTimer::timeout, this, &Bridge::refresh);
    m_timer.start();
    QTimer::singleShot(0, this, &Bridge::refresh);
}
Bridge::~Bridge() { if (m_registered) QDBusConnection::sessionBus().unregisterService("org.winix.CopyPlasmaBridge"); }
void Bridge::setActive(bool value) {
    if(!value){m_presented.clear();m_activationQueue.clear();m_activationKey.clear();}
    if (m_active != value) { m_active = value; Q_EMIT activeChanged(); }
}
void Bridge::requestActivation(){
    if(!m_active||!m_activationKey.isEmpty()||m_activationQueue.isEmpty())return;
    m_activationKey=m_activationQueue.takeFirst();
    m_activationSerial=KWaylandExtras::lastInputSerial(nullptr);
    const QString host="org.winix.Explorer";
    const auto appId=QStandardPaths::locate(QStandardPaths::GenericDataLocation,"applications/"+host+".desktop").isEmpty()?QStringLiteral("org.winix.Copy"):host;
    // Plasma already has window-management privileges. Obtain a fresh token
    // here: an inactive viewer cannot obtain one for itself on Wayland.
    KWaylandExtras::requestXdgActivationToken(nullptr,m_activationSerial,appId);
}
void Bridge::setLiveJobs(int count) {
    count = qMax(0, count);
    if (m_liveJobs == count) return;
    m_liveJobs = count;
    Q_EMIT liveJobsChanged();
    if (m_liveJobs > 128 && m_active) fallBack(QStringLiteral("The viewer's 128 active-operation limit was exceeded."));
    else if (m_deliveryFailed) refresh();
}
void Bridge::fallBack(const QString &reason) {
    if (m_deliveryFailed) { m_retry.start(); return; }
    // Invalidate all outstanding deliveries and probes before starting a new
    // recovery attempt. Late replies must not disable a recovered presentation.
    ++m_generation;
    m_deliveryFailed = true;
    setActive(false);
    m_retry.start();
    qWarning().noquote() << "Winix Copy: native progress restored; automatic retry pending:" << reason;
    auto release = QDBusMessage::createMethodCall(service, "/WinixCopy", iface, "ReleasePresentation");
    QDBusConnection::sessionBus().asyncCall(release, 1000);
}
void Bridge::refresh() {
    WinixCopyConfig::Snapshot settings(m_config);
    if (!m_registered || !settings.value("Integration/Enabled", false).toBool()) {
        setActive(false);
        m_retry.stop();
        return;
    }
    if (m_probePending || m_retry.isActive()) return;
    if (m_liveJobs > 128) {
        fallBack(QStringLiteral("The viewer's 128 active-operation limit was exceeded."));
        return;
    }
    m_probePending = true;
    const auto generation = m_generation;
    // Protocol 3 verifies both the viewer's readiness and the current live-job
    // capacity before taking presentation back from Plasma. Older viewers keep
    // native progress visible until they are upgraded/restarted.
    auto msg = QDBusMessage::createMethodCall(service, "/WinixCopy", iface, "ResumePresentation");
    msg << m_liveJobs;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 1000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation] {
        QDBusPendingReply<int> reply = *watcher;
        watcher->deleteLater();
        m_probePending = false;
        if (generation != m_generation) { refresh(); return; }
        WinixCopyConfig::Snapshot settings(m_config);
        if (!settings.value("Integration/Enabled", false).toBool()) { setActive(false); return; }
        if (reply.isError() || reply.value() != 3) {
            fallBack(reply.isError() ? reply.error().message() : QStringLiteral("The viewer is not ready for presentation protocol 3."));
            return;
        }
        if (m_liveJobs > 128) {
            fallBack(QStringLiteral("The viewer's 128 active-operation limit was exceeded."));
            return;
        }
        if (m_deliveryFailed) qInfo("Winix Copy: progress forwarding recovered automatically.");
        m_deliveryFailed = false;
        setActive(true);
    });
}
void Bridge::configurationChanged() {
    ++m_generation;
    m_deliveryFailed = false;
    m_retry.stop();
    refresh();
}
void Bridge::publish(const QString &key, const QVariantMap &data) {
    // Keep confirmed terminal results for previously presented jobs even while
    // Plasma temporarily shows progress. Ordinary snapshots wait for readiness.
    if (!m_active && !(m_deliveryFailed && data.value("state").toString()=="stopped")) return;
    auto msg = QDBusMessage::createMethodCall(service, "/WinixCopy", iface, "Update");
    msg << m_prefix + key << QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(data)).toJson(QJsonDocument::Compact));
    const auto generation=m_generation;
    auto *delivery=new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg,1000),this);
    connect(delivery,&QDBusPendingCallWatcher::finished,this,[this,delivery,generation]{
        QDBusPendingReply<bool> reply=*delivery;delivery->deleteLater();
        if(generation!=m_generation||!m_active||(!reply.isError()&&reply.value()))return;
        fallBack(reply.isError() ? reply.error().message() : QStringLiteral("The viewer rejected a progress update."));
    });
    if(data.value("state").toString()!="stopped"&&!m_presented.contains(key)){
        m_presented.insert(key);
        if(KWindowSystem::isPlatformWayland()){m_activationQueue.append(key);requestActivation();}
    }
}
void Bridge::forget(const QString &key) {
    m_presented.remove(key);m_activationQueue.removeAll(key);
    // Source-side log bindings must also be retired for jobs ending while the
    // native interface owns presentation during a temporary outage.
    auto msg = QDBusMessage::createMethodCall(service, "/WinixCopy", iface, "Remove");
    msg << m_prefix + key;
    QDBusConnection::sessionBus().asyncCall(msg, 1000);
}
void Bridge::receiveCommand(const QString &token, const QString &action) {
    if (m_active && token.startsWith(m_prefix)) Q_EMIT command(token.mid(m_prefix.size()), action);
}
class WinixCopyPlugin : public QQmlExtensionPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlExtensionInterface_iid)
public:
    void registerTypes(const char *uri) override { qmlRegisterType<Bridge>(uri, 1, 0, "Bridge"); }
};
#include "bridge.moc"
