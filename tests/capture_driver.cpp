// SPDX-License-Identifier: GPL-3.0-or-later
#include <QApplication>
#include <KIO/JobTracker>
#include <KJobTrackerInterface>
#include <KUiServerV2JobTracker>
#include <memory>
#include <KIO/DeleteJob>
#include <KIO/RestoreJob>
#include <KIO/BatchRenameJob>
#include <QDir>
#include <QFile>
#include <unistd.h>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QSocketNotifier>
#include <QUrl>
#include <KIO/CopyJob>
#include <cstdio>
#include <csignal>
#include <sys/resource.h>
static pid_t writerProcess(const QString &path){
    // Delivery is now a child of the recovery service. Match the exact
    // operation manifest instead of guessing from the newest helper.
    for(const auto &entry:QDir("/proc").entryList(QDir::Dirs|QDir::NoDotAndDotDot)){
        bool valid=false;const auto pid=entry.toInt(&valid);if(!valid||pid<=0)continue;
        QFile cmdline("/proc/"+entry+"/cmdline");if(!cmdline.open(QIODevice::ReadOnly))continue;
        const auto args=cmdline.readAll().split('\0');
        if(args.size()<3||!args[0].endsWith("/winix-copy-log-writer"))continue;
        if(args[1]==path.toUtf8())return pid;
        if(args[1]!="--recover")continue;
        QFile manifest(QString::fromUtf8(args[2])+"/manifest.json");if(!manifest.open(QIODevice::ReadOnly))continue;
        if(QJsonDocument::fromJson(manifest.readAll()).object().value("database").toString()==path)return pid;
    }
    return -1;
}
// Keep the originating KIO process alive while the external settings CLI changes.
static int settingsSession(QApplication &app) {
    QCoreApplication::setQuitLockEnabled(false);
    app.setQuitOnLastWindowClosed(false);
    QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read, &app);
    QByteArray pending;
    QObject::connect(&input, &QSocketNotifier::activated, &app, [&] {
        char bytes[8192]; const auto size = ::read(STDIN_FILENO, bytes, sizeof(bytes));
        if (size <= 0) { app.quit(); return; }
        pending.append(bytes, size);
        while (pending.contains('\n')) {
            const auto end = pending.indexOf('\n');
            const auto request = QJsonDocument::fromJson(pending.left(end)).object(); pending.remove(0, end+1);
            auto *job = KIO::copy(QUrl::fromLocalFile(request["source"].toString()), QUrl::fromLocalFile(request["destination"].toString()), KIO::HideProgressInfo);
            QObject::connect(job, &KJob::finished, &app, [job] {
                const QJsonObject report{{"error", job->error()}, {"log", job->property("winixcopyLogPath").toString()},
                    {"hasLogger", job->property("winixcopyLogPath").isValid()}, {"pid", qint64(getpid())}};
                std::puts(QJsonDocument(report).toJson(QJsonDocument::Compact).constData()); std::fflush(stdout);
            });
        }
    });
    return app.exec();
}
int main(int argc,char**argv){
    struct rlimit noCore{0,0};setrlimit(RLIMIT_CORE,&noCore);
    QApplication app(argc,argv);app.setDesktopFileName("org.winix.Explorer");
    if (argc == 2 && app.arguments()[1] == "--settings-session") return settingsSession(app);
    if(argc<4||argc>5)return 2;
    const auto args=app.arguments();const QString mode=args[1];
    const QUrl source=QUrl::fromUserInput(args[2],QDir::currentPath()),destination=QUrl::fromUserInput(args[3],QDir::currentPath());
    const bool visible=argc==5&&args[4]=="--visible";
    std::unique_ptr<KUiServerV2JobTracker> tracker;
    if(visible){tracker=std::make_unique<KUiServerV2JobTracker>();KIO::setJobTracker(tracker.get());}
    const KIO::JobFlags flags=visible?KIO::DefaultFlags:KIO::HideProgressInfo;
    KJob *job=nullptr;
    if(mode=="delete")job=KIO::del(source,flags);
    else if(mode=="trash")job=KIO::trash(source,flags);
    else if(mode=="restore")job=KIO::restoreFromTrash({source},flags);
    else if(mode=="link")job=KIO::link(source,destination,flags);
    else if(mode=="rename-as")job=KIO::moveAs(source,destination,flags);
    else if(mode=="batch-rename"){
        QList<QUrl> files;QDir folder(source.toLocalFile());for(const auto &name:folder.entryList(QDir::Files,QDir::Name))files.append(QUrl::fromLocalFile(folder.filePath(name)));
        job=KIO::batchRename(files,"renamed-###",1,'#',flags);
    }else{
        auto *copy=mode=="move"?KIO::move(source,destination,flags):KIO::copy(source,destination,mode=="overwrite"?KIO::JobFlags(flags|KIO::Overwrite):flags);
        if(mode=="skip")copy->setAutoSkip(true);
        if(mode=="rename")copy->setAutoRename(true);
        job=copy;
    }
    // Error fixtures must receive the native terminal error, not leave a
    // modal skip/authorization dialog waiting in an offscreen session.
    if(mode=="copy-no-ui")job->setUiDelegate(nullptr);
    if(visible){KIO::getJobTracker()->unregisterJob(job);job->setProperty("immediateProgressReporting",true);KIO::getJobTracker()->registerJob(job);}
    int done=0;bool triggered=false;QString injected;
    if(auto *copy=qobject_cast<KIO::CopyJob*>(job))QObject::connect(copy,&KIO::CopyJob::copyingDone,&app,[&](KIO::Job*,const QUrl&,const QUrl&,const QDateTime&,bool directory,bool){
        if(directory)return;
        ++done;
        if(done>=20&&!triggered){
            triggered=true;
            if(mode=="cancel")QTimer::singleShot(0,job,[job]{job->kill(KJob::EmitResult);});
            if(mode=="runtime-failure"||mode=="writer-crash"||mode=="writer-truncate"||mode=="writer-hang"){
                const auto path=job->property("winixcopyLogPath").toString();
                const auto pid=writerProcess(path);
                if(mode=="runtime-failure"){
                    // Keep the fault active across automatic writer restarts.
                    QFile marker(qEnvironmentVariable("WINIXCOPY_TEST_STORAGE_FAULT"));
                    if(marker.open(QIODevice::WriteOnly|QIODevice::Truncate)&&marker.write("full")==4)injected="storage-full";
                }else if(pid>0&&mode=="writer-crash"){
                    if(::kill(pid,SIGBUS)==0)injected="SIGBUS";
                }else if(pid>0&&mode=="writer-hang"){
                    if(::kill(pid,SIGSTOP)==0)injected="SIGSTOP";
                }else if(pid>0&&mode=="writer-truncate"){
                    QFile shm(path+"-shm");
                    if(shm.open(QIODevice::WriteOnly|QIODevice::Truncate))injected="truncated-shm";
                }
            }
        }
    });
    int result=0;
    // Capture finalizes on finished(); result() observes that final log status.
    QObject::connect(job,&KJob::result,&app,[&]{
        result=job->error()?1:0;
        const QJsonObject report{{"error",job->error()},{"message",job->error()?job->errorString():QString()},{"completed",done},{"log",job->property("winixcopyLogPath").toString()},{"logError",job->property("winixcopyLogError").toString()},{"injected",injected}};
        std::puts(QJsonDocument(report).toJson(QJsonDocument::Compact).constData());app.quit();
    });
    QTimer::singleShot(120000,&app,[&]{job->kill(KJob::EmitResult);result=2;app.quit();});
    app.exec();return result;
}
