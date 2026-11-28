// SPDX-License-Identifier: GPL-3.0-or-later
// Recovery delivery and SQL live in helpers, never the KIO/UI processes.
#include "logoutbox.h"
#include "logstore.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QMap>
#include <QProcess>
#include <QThread>
#include <QTimer>
#include <QSet>
#include <map>
#include <cerrno>
#include <memory>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace WinixCopyLog {
namespace {
class Lease {
    int fd=-1;
public:
    ~Lease(){if(fd>=0)::close(fd);}
    bool acquire(const QString &file,bool create=true) {
        fd=::open(QFile::encodeName(file).constData(),O_RDWR|(create?O_CREAT:0)|O_CLOEXEC|O_NOFOLLOW,0600);
        struct stat info;
        return fd>=0&&::fstat(fd,&info)==0&&S_ISREG(info.st_mode)&&info.st_uid==getuid()&&info.st_nlink==1&&::flock(fd,LOCK_EX|LOCK_NB)==0;
    }
};
void publish(const QString &box,QJsonObject &status,const QString &error={},bool busy=false) {
    status["error"]=error;status["busy"]=busy;status["progress"]=QString::number(QDateTime::currentMSecsSinceEpoch());
    status["pid"]=QString::number(QCoreApplication::applicationPid());
    QString ignored;Recovery::json(Recovery::runtime(box)+"/delivery.json",status,ignored,false);
}
}
int runLogRecovery(const QString &box) {
    const auto manifest=Recovery::readJson(box+"/manifest.json");
    const auto target=manifest.value("database").toString();
    if(manifest.value("version").toInt()!=1||target.isEmpty()||box!=Recovery::path(target))return 2;
    Lease lease;if(!lease.acquire(box+"/delivery.lease"))return 0;
    auto status=Recovery::readJson(Recovery::runtime(box)+"/delivery.json");status["done"]=false;
    // Runtime status is a cache. After reboot or a publisher crash, derive it
    // again from the durable originals, including the last rename-before-status
    // window. Never infer successful delivery from a cached high-water mark.
    const auto originalNames=Recovery::batches(box);
    const auto newest=originalNames.isEmpty()?0:originalNames.back().section('.',0,0).toULongLong();
    auto counted=Recovery::readJson(Recovery::runtime(box)+"/published.json");
    const auto reconstructed=Recovery::readJson(Recovery::runtime(box)+"/reconstructed.json");
    if(reconstructed.value("ticket").toString().toULongLong()>counted.value("ticket").toString().toULongLong())counted=reconstructed;
    if(counted.isEmpty()||counted.value("ticket").toString().toULongLong()<newest){
        qint64 retainedResults=0;quint64 retainedTicket=0;QString scanError;
        for(const auto &name:originalNames){
            std::deque<Protocol::Event> batch;
            if(!Recovery::readBatch(box+"/"+name,batch,scanError)){publish(box,status,scanError);return 1;}
            for(const auto &event:batch)if(Recovery::outcome(event))++retainedResults;
            retainedTicket=batch.back().ticket;
        }
        QString ignored;Recovery::json(Recovery::runtime(box)+"/reconstructed.json",{{"results",QString::number(retainedResults)},{"ticket",QString::number(retainedTicket)}},ignored,false);
    }
    if(manifest.value("volume").toString().isEmpty()||Recovery::volume(target)!=manifest.value("volume").toString()){
        publish(box,status,"The original log volume is unavailable; events retained locally.");return 1;
    }
    const QFileInfo file(target);
    if(!file.exists()){
        QFile reserve(target);if(reserve.open(QIODevice::WriteOnly|QIODevice::NewOnly)){reserve.setPermissions(QFile::ReadOwner|QFile::WriteOwner);reserve.close();}
    }
    if(!QFileInfo(target).isFile()||QFileInfo(target).isSymLink()){
        publish(box,status,"The original log file is unavailable; events retained locally.");return 1;
    }
    LogStore writer;publish(box,status,{},true);
    if(!writer.open(target,manifest.value("operation").toString(),manifest.value("scope").toString(),manifest.value("publisher").toString().toLongLong(),manifest.value("operation_id").toString(),manifest.value("created").toString().toLongLong())){
        const auto error=writer.failure;writer.suspend();publish(box,status,error);return 1;
    }
    status=writer.deliveryStatus();publish(box,status,status.value("error").toString());
    QString lastFile;bool corrupt=false;QElapsedTimer retry;retry.start();int backoff=2000;
    for(;;){
        // A removed journal has no publisher lease left to acquire. Do not
        // leave an idle SQL process polling its missing directory forever.
        if(!QFileInfo::exists(box+"/manifest.json")){writer.suspend();return 1;}
        const auto names=Recovery::batches(box);
        for(const auto &name:names){
            if(name<=lastFile)continue;
            std::deque<Protocol::Event> events;QString error;
            if(!Recovery::readBatch(box+"/"+name,events,error)){publish(box,status,error);corrupt=true;break;}
            // Check again before each transaction: never fall through to the
            // bare mountpoint and silently write to a different filesystem.
            if(Recovery::volume(target)!=manifest.value("volume").toString()){
                writer.suspend();publish(box,status,"The original log volume disconnected; events retained locally.");return 1;
            }
            publish(box,status,status.value("error").toString(),true);
            // A consumer can observe the atomic rename just before the producer
            // finishes syncing that directory. Confirm the directory ourselves
            // before SQL: visibility alone must never stand in for durability.
            const int directory=::open(QFile::encodeName(box).constData(),O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
            const bool durable=directory>=0&&::fsync(directory)==0;
            if(directory>=0)::close(directory);
            if(!durable){writer.suspend();publish(box,status,"Cannot confirm local journal durability; original batches retained.");return 1;}
            if(!writer.deliver(events)){
                const auto error=writer.failure;writer.suspend();publish(box,status,error);return 1;
            }
            status=writer.deliveryStatus();publish(box,status,status.value("error").toString());lastFile=name;
        }
        if(corrupt){writer.suspend();return 1;}
        if(status.value("deferred").toString().toLongLong()>0&&retry.elapsed()>=backoff){
            lastFile.clear();retry.restart();backoff=qMin(30000,backoff*2);continue;
        }
        // A visible seal can still be undergoing its final directory sync.
        // Hold the publisher lease through the final scan and removal, including
        // for legacy publishers. Never create their not-yet-acquired lease.
        Lease publisher;
        if(publisher.acquire(box+"/publisher.lease",false)){
            // The producer may have appended its final batch after our scan.
            // Re-read it before deciding that the stable journal is complete.
            if(Recovery::batches(box)!=names)continue;
            if(status.value("deferred").toString().toLongLong()>0){writer.suspend();return 1;}
            const auto closed=Recovery::readJson(box+"/closed.json");
            const auto published=Recovery::readJson(Recovery::runtime(box)+"/published.json");
            const auto expectedTicket=qMax(closed.value("ticket").toString().toULongLong(),published.value("ticket").toString().toULongLong());
            const auto expectedResults=qMax(closed.value("results").toString().toLongLong(),published.value("results").toString().toLongLong());
            if(status.value("confirmed_ticket").toString().toULongLong()<expectedTicket
                ||status.value("confirmed_results").toString().toLongLong()<expectedResults){
                writer.suspend();publish(box,status,"The sealed journal has missing events; remaining originals retained.");return 1;
            }
            if(writer.stopped){
                publish(box,status,{},true);writer.close();
                if(!writer.failure.isEmpty()){publish(box,status,writer.failure);return 1;}
            }else{
                writer.close("The publisher ended without a confirmed operation result.");
                // This warning is about native evidence, not a lost log event.
            }
            status["done"]=true;publish(box,status);
            // All original events and the Finish are committed. A lost status
            // update before this point is safe: receipts make replay idempotent.
            QDir(box).removeRecursively();return 0;
        }
        // New batches are immutable atomic renames. No polling of SQLite and
        // no database transaction/fsync while this publisher is idle.
        QThread::msleep(80);
    }
}
int runRecoveryService(const QString &folder) {
    if(folder!=Recovery::root()||!QDir(folder).exists())return 2;
    Lease service;if(!service.acquire(folder+"/service.lease"))return 0;
    QString ignored;Recovery::atomic(folder+"/service.pid",QByteArray::number(QCoreApplication::applicationPid()),ignored,false);
    struct Job {std::unique_ptr<QProcess> process;int failures=0;qint64 retry=0,pendingSince=0,started=0;quint64 confirmed=0;};
    std::map<QString,Job> jobs;
    QTimer timer;
    auto tick=[&]{
        const qint64 now=QDateTime::currentMSecsSinceEpoch();
        const auto boxes=QDir(folder).entryList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name);
        QSet<QString> retained;
        for(const auto &name:boxes){
            if(name.size()!=64)continue;
            const auto box=folder+"/"+name;
            if(!QFileInfo::exists(box+"/manifest.json"))continue;
            retained.insert(box);auto &job=jobs[box];
            if(job.process){
                job.process->readAllStandardError();job.process->readAllStandardOutput();
                if(job.process->state()!=QProcess::NotRunning){
                    auto status=Recovery::readJson(Recovery::runtime(box)+"/delivery.json");
                    const auto progress=status.value("progress").toString().toLongLong();
                    auto published=Recovery::readJson(Recovery::runtime(box)+"/published.json");
                    const auto reconstructed=Recovery::readJson(Recovery::runtime(box)+"/reconstructed.json");
                    if(reconstructed.value("ticket").toString().toULongLong()>published.value("ticket").toString().toULongLong())published=reconstructed;
                    const auto confirmed=status.value("confirmed_ticket").toString().toULongLong();
                    const bool pending=published.value("ticket").toString().toULongLong()>confirmed;
                    if(!pending||confirmed>job.confirmed)job.pendingSince=0;
                    job.confirmed=confirmed;
                    if(pending&&!job.pendingSince)job.pendingSince=now;
                    const bool stalledBusy=status.value("busy").toBool()&&progress>0&&now-progress>=Protocol::writerWorkTimeoutMs;
                    const bool stalledIdle=pending&&job.pendingSince&&now-job.pendingSince>=Protocol::writerWorkTimeoutMs&&(status.value("error").toString().isEmpty()||status.value("delivery_timeout").toBool());
                    const bool ownStatus=status.value("pid").toString()==QString::number(job.process->processId());
                    const bool stalledStartup=!ownStatus&&job.started>0&&now-job.started>=Protocol::writerWorkTimeoutMs;
                    if(((stalledBusy||stalledIdle)&&ownStatus)||stalledStartup){
                        publish(box,status,"The SQL worker made no committed progress for sixty seconds; events retained for retry.");
                        job.process->kill();
                    }
                    continue;
                }
                auto status=Recovery::readJson(Recovery::runtime(box)+"/delivery.json");
                if(status.value("error").toString().isEmpty())publish(box,status,"The SQL worker stopped before confirming delivery; retained events will be retried.");
                job.process.reset();++job.failures;job.pendingSince=0;job.confirmed=0;
                job.retry=now+qMin(30000,1000*(1<<qMin(job.failures,5)));
            }
            if(now<job.retry)continue;
            // A worker stuck in kernel I/O may still hold this lease even after
            // SIGKILL. Never start a second SQL writer on that database.
            {Lease probe;if(!probe.acquire(box+"/delivery.lease")){job.retry=now+2000;continue;}}
            job.process=std::make_unique<QProcess>();
            job.started=now;
            job.process->setProcessChannelMode(QProcess::SeparateChannels);
            job.process->start(Protocol::executable(),{"--recover",box});
            if(!job.process->waitForStarted(1000)){
                auto status=Recovery::readJson(Recovery::runtime(box)+"/delivery.json");publish(box,status,"Cannot start the recovery SQL worker; events retained.");
                job.process.reset();job.retry=now+2000;
            }
        }
        for(auto it=jobs.begin();it!=jobs.end();){
            if(!retained.contains(it->first)){
                if(it->second.process&&it->second.process->state()!=QProcess::NotRunning){
                    it->second.process->kill();++it;
                }else it=jobs.erase(it);
            }else ++it;
        }
        if(retained.isEmpty()&&jobs.empty())QCoreApplication::quit();
    };
    QObject::connect(&timer,&QTimer::timeout,QCoreApplication::instance(),tick);timer.start(500);tick();
    return QCoreApplication::exec();
}
}
