// SPDX-License-Identifier: GPL-3.0-or-later
#include "operationlog.h"
#include "logsettings.h"
#include "logprotocol.h"
#include "logoutbox.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <chrono>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#ifdef Q_OS_LINUX
#include <sys/sysmacros.h>
#endif
#include <unistd.h>
#include <cerrno>

namespace WinixCopyLog {
using namespace Protocol;
QString directory() { return settings().directory; }
QString safeUrl(const QUrl &url) {
    return url.adjusted(QUrl::RemovePassword | QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::StripTrailingSlash).toString(QUrl::FullyEncoded);
}
static bool legacyRecording(const QString &path) {
#ifdef Q_OS_LINUX
    // Old writers lock the database itself. Never open/close that inode while
    // SQLite has it open: close() would discard this process's POSIX locks.
    struct stat info;
    if (::stat(QFile::encodeName(path).constData(),&info) != 0) return false;
    QFile locks("/proc/locks"); if (!locks.open(QIODevice::ReadOnly)) return false;
    for (;;) {
        const auto line = locks.readLine(); if (line.isEmpty()) break;
        const auto fields = line.simplified().split(' ');
        if (fields.size() < 8 || fields[1] != "FLOCK" || fields[3] != "WRITE") continue;
        const auto inode = fields[5].split(':');
        if (inode.size() == 3 && inode[0].toULongLong(nullptr,16) == major(info.st_dev)
            && inode[1].toULongLong(nullptr,16) == minor(info.st_dev)
            && inode[2].toULongLong() == info.st_ino) return true;
    }
#else
    Q_UNUSED(path);
#endif
    return false;
}
bool isRecording(const QString &path) {
    const int fd = ::open(QFile::encodeName(path+".lease").constData(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if (fd < 0) return errno == ENOENT && legacyRecording(path);
    struct stat info;
    const bool safe = ::fstat(fd,&info)==0 && S_ISREG(info.st_mode)
        && info.st_uid==getuid() && info.st_nlink==1;
    const bool locked = safe && flock(fd,LOCK_EX|LOCK_NB) != 0 && errno == EWOULDBLOCK;
    ::close(fd); return locked;
}
struct Writer::Private {
    QString filename,operation,scope,failure,box;
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::deque<Event> queue;
    std::thread thread;
    bool initialized=false,closing=false,finished=false,disabled=false,ending=false;
    bool started=false;
    quint64 issued=0,durable=0;
    qint64 queuedBytes=0,results=0;
    qint64 observedResults=0;
    int peak=0,publisher=-1;
    ~Private(){if(publisher>=0)::close(publisher);}
    void fail(const QString &why) {
        {std::lock_guard guard(mutex);if(failure.isEmpty())failure=why;initialized=true;wake.notify_all();}
        // A failure of the local safety net is different from a target retry.
        // Keep its warning visible; never claim that unsaved RAM is durable.
        QString ignored;Recovery::json(Recovery::runtime(box)+"/publisher-warning.json",{{"error",why},{"local_failure",true}},ignored,false);
    }
    bool submit(Event e) {
        if(disabled)return true;
        if((e.type==Item||e.type==Inventory||e.type==BeginAttempt||e.type==Result)&&e.identity.isEmpty())e.identity=QString::fromLatin1(QCryptographicHash::hash(e.source.toUtf8(),QCryptographicHash::Sha256).toHex());
        std::unique_lock lock(mutex);
        if(Recovery::outcome(e))++observedResults;
        if(!failure.isEmpty()||closing||finished||ending)return false;
        if(Protocol::encodedSize(e)>Protocol::maxFrame-5){
            lock.unlock();fail("A log event exceeds the recovery frame size limit; further log events cannot be guaranteed.");return false;
        }
        // Target I/O never occupies this queue: the local outbox drains it.
        if(!wake.wait_for(lock,std::chrono::milliseconds(500),[&]{return (queue.size()<8192&&queuedBytes<=8*1024*1024)||!failure.isEmpty()||closing||finished||ending;})){
            lock.unlock();fail("The local recovery journal could not keep up; further log events cannot be guaranteed.");return false;
        }
        if(!failure.isEmpty()||closing||finished||ending)return false;
        e.ticket=++issued;e.time=QDateTime::currentMSecsSinceEpoch();
        queuedBytes+=128+2*(e.source.size()+e.destination.size()+e.detail.size()+e.kind.size()+e.state.size()+e.identity.size()+e.name.size());
        if(e.type==Finish)ending=true;
        queue.push_back(std::move(e));peak=qMax(peak,int(queue.size()));wake.notify_all();return true;
    }
    bool await(quint64 target,bool done=false,int timeout=Protocol::writerWorkTimeoutMs,bool warn=true) {
        QElapsedTimer deadline;deadline.start();
        for(;;){
            if(deadline.elapsed()>=timeout){
                if(!warn)return false;
                QString ignored;Recovery::json(Recovery::runtime(box)+"/publisher-warning.json",{{"error","Log delivery remains unconfirmed after sixty seconds; retained events will be retried."},{"target",QString::number(target)}},ignored,false);
                return false;
            }
            {std::unique_lock lock(mutex);if(!failure.isEmpty())return false;if(durable<target){wake.wait_for(lock,std::chrono::milliseconds(50));continue;}}
            const auto state=Recovery::status(filename);
            if(state.value("confirmed_ticket").toString().toULongLong()>=target&&(!done||state.value("done").toBool()))return true;
            if(!state.value("error").toString().isEmpty())return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
        }
    }
    bool sync() {
        if(disabled)return true;
        if(!submit(Event{.type=Barrier}))return false;
        quint64 target;{std::lock_guard guard(mutex);target=issued;}
        return await(target);
    }
    bool persist() {
        if(disabled)return true;
        if(!submit(Event{.type=Barrier}))return false;
        std::unique_lock lock(mutex);const auto target=issued;
        if(wake.wait_for(lock,std::chrono::seconds(2),[&]{return durable>=target||!failure.isEmpty()||finished;})&&durable>=target)return true;
        if(!failure.isEmpty())return false;
        lock.unlock();QString ignored;
        Recovery::json(Recovery::runtime(box)+"/publisher-warning.json",{{"error","Local log journal durability is still unconfirmed."},{"local_pending",true},{"target",QString::number(target)}},ignored,false);
        return false;
    }
    void run() {
        struct Completion{Private *self;~Completion(){std::lock_guard guard(self->mutex);self->finished=true;self->initialized=true;self->wake.notify_all();}}completion{this};
        const auto executable=Protocol::executable();
        const bool helperAvailable=!executable.isEmpty()&&QFileInfo(executable).isExecutable();
        Recovery::start();
        QElapsedTimer start;start.start();
        while(helperAvailable&&Recovery::readJson(Recovery::runtime(box)+"/delivery.json").isEmpty()&&start.elapsed()<5000){
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
            if(start.elapsed()>1000&&start.elapsed()%1000<40)Recovery::start();
        }
        if(Recovery::readJson(Recovery::runtime(box)+"/delivery.json").isEmpty()){
            QString ignored;Recovery::json(Recovery::runtime(box)+"/publisher-warning.json",{{"error",helperAvailable?"The log recovery helper did not start; events will be retained locally.":"The log helper is missing; events will be retained locally."},{"until_started",true}},ignored,false);
        }
        {std::lock_guard guard(mutex);initialized=true;wake.notify_all();}
        for(;;){
            std::deque<Event> batch;bool close=false;
            {
                std::unique_lock lock(mutex);
                wake.wait_for(lock,std::chrono::milliseconds(100),[&]{return !queue.empty()||closing||!failure.isEmpty();});
                if(!failure.isEmpty())return;
                close=queue.empty()&&closing;
                if(!queue.empty()){
                    const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(80);
                    while(queue.size()<512&&!closing&&!ending){if(queue.back().type==Barrier)break;if(wake.wait_until(lock,deadline)==std::cv_status::timeout)break;}
                    qint64 bytes=5;
                    while(!queue.empty()&&batch.size()<1024){
                        const auto next=Protocol::encodedSize(queue.front());
                        if(bytes+next>Protocol::maxFrame)break;
                        bytes+=next;batch.push_back(std::move(queue.front()));queue.pop_front();
                    }
                    queuedBytes=0;for(const auto &e:queue)queuedBytes+=128+2*(e.source.size()+e.destination.size()+e.detail.size()+e.kind.size()+e.state.size()+e.identity.size()+e.name.size());
                    wake.notify_all();
                }
            }
            if(batch.empty()&&!close)continue;
            QString error;
            if(!batch.empty()){
                // Do not send or acknowledge until the original batch is durable.
                if(!Recovery::append(box,batch,error)){fail("Local recovery journal failure: "+error);return;}
                for(const auto &e:batch)if(Recovery::outcome(e))++results;
                Recovery::json(Recovery::runtime(box)+"/published.json",{{"results",QString::number(results)},{"ticket",QString::number(batch.back().ticket)}},error,false);
                {std::lock_guard guard(mutex);durable=batch.back().ticket;wake.notify_all();}
            }
            if(close||(!batch.empty()&&batch.back().type==Finish)){
                if(!Recovery::seal(box,durable,results,error)){fail("Cannot seal the local recovery journal: "+error);return;}
                if(publisher>=0){::close(publisher);publisher=-1;}
                // Native completion must not wait for an unavailable target.
                // Healthy delivery gets a short grace; the service owns retries.
                if(!batch.empty())await(batch.back().ticket,true,2000,false);
                return;
            }
        }
    }
};
Writer::Writer(const QString &operation,const QString &scope) : d(std::make_shared<Private>()) {
    d->operation=operation;d->scope=scope;
    const auto preferences = settings();
    if (!preferences.enabled || qEnvironmentVariable("WINIXCOPY_LOG_ENABLED") == "0") { d->disabled = true; return; }
    const QString folder=preferences.directory;
    const bool existed=QDir(folder).exists();
    // Failure of the target volume must not prevent local event retention.
    if(QDir().mkpath(folder)&&!existed)QFile::setPermissions(folder,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner);
    d->filename=folder+"/"+QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss-zzz")+"_"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".sqlite";
    QFile file(d->filename);
    if(file.open(QIODevice::WriteOnly|QIODevice::NewOnly)){file.setPermissions(QFile::ReadOwner|QFile::WriteOwner);file.close();}
    if(!Recovery::create(d->filename,operation,scope,d->publisher,d->failure))return;
    d->box=Recovery::path(d->filename);
    d->started=true;
    d->thread=std::thread([state=d]{state->run();});
    std::unique_lock lock(d->mutex);d->wake.wait(lock,[&]{return d->initialized;});
}
Writer::~Writer(){
    bool finished;
    {std::unique_lock lock(d->mutex);d->closing=true;d->wake.notify_all();
        d->wake.wait_for(lock,std::chrono::seconds(2),[&]{return !d->started||d->finished;});finished=d->finished;}
    if(d->thread.joinable()){
        if(finished)d->thread.join();
        // A local filesystem syscall cannot be cancelled safely. Shared state
        // outlives this Writer; native KIO/GUI destruction remains bounded.
        else d->thread.detach();
    }
}
QString Writer::path()const{return d->filename;}
QString Writer::error()const{
    {std::lock_guard guard(d->mutex);if(!d->failure.isEmpty())return d->failure;}
    if(d->disabled||d->filename.isEmpty())return {};
    const auto state=Recovery::status(d->filename);
    return state.value("error").toString();
}
bool Writer::accepting()const{std::lock_guard guard(d->mutex);return d->failure.isEmpty();}
void Writer::item(const QString&s,const QString&t,const QString&k,qint64 size,const QString&state,const QString&detail,int code,const QString&identity,const QString&name){d->submit({.type=Protocol::Item,.source=s,.destination=t,.kind=k,.state=state,.detail=detail,.identity=identity,.name=name,.size=size,.code=code});}
void Writer::plan(const QJsonObject &description){d->submit({.type=Protocol::Plan,.detail=QString::fromUtf8(QJsonDocument(description).toJson(QJsonDocument::Compact))});}
void Writer::inventory(const QString&s,const QString&t,const QString&k,qint64 size,const QString&identity,const QJsonObject &snapshot){d->submit({.type=Protocol::Inventory,.source=s,.destination=t,.kind=k,.state="Pending",.detail=QString::fromUtf8(QJsonDocument(snapshot).toJson(QJsonDocument::Compact)),.identity=identity,.size=size});}
void Writer::begin(const QString&s,const QString&t,const QString&k,qint64 size,const QString&detail,const QString&identity,const QJsonObject &snapshot){d->submit({.type=Protocol::BeginAttempt,.source=s,.destination=t,.kind=k,.state="Running",.detail=QString::fromUtf8(QJsonDocument(QJsonObject{{"source",snapshot},{"detail",detail}}).toJson(QJsonDocument::Compact)),.identity=identity,.size=size});}
void Writer::result(const QString&s,const QString&t,const QString&k,const QString&state,const QString&detail,int code,const QString&identity,const QString&action,const QString&displayState){d->submit({.type=Protocol::Result,.source=s,.destination=t,.kind=k,.state=state,.detail=QString::fromUtf8(QJsonDocument(QJsonObject{{"detail",detail},{"action",action},{"displayState",displayState}}).toJson(QJsonDocument::Compact)),.identity=identity,.code=code});}
void Writer::subtree(const QString&s,const QString&t,const QString&state,const QString&detail){d->submit({.type=Protocol::Subtree,.source=s,.destination=t,.state=state,.detail=detail});}
void Writer::renameDestination(const QString&s,const QString&t){d->submit({.type=Protocol::Rename,.source=s,.destination=t});}
void Writer::incomplete(const QString&reason){d->submit({.type=Protocol::Incomplete,.detail=reason});}
bool Writer::flush(){return d->sync();}
bool Writer::persist(){return d->persist();}
void Writer::finish(int code,const QString&reason){
    d->submit({.type=Protocol::Finish,.detail=reason,.code=code});
    bool finished;qint64 observed;
    {std::unique_lock lock(d->mutex);d->wake.wait_for(lock,std::chrono::seconds(5),[&]{return !d->started||d->finished;});finished=d->finished;observed=d->observedResults;}
    if(finished&&d->thread.joinable())d->thread.join();
    else if(d->started&&!finished){
        QJsonObject state{{"error","The local journal has not finished after five seconds; remaining results are unconfirmed."},{"local_pending",true},{"target",QString::number(d->issued)}};QString ignored;
        Recovery::json(Recovery::runtime(d->box)+"/published.json",{{"results",QString::number(observed)}},ignored,false);
        Recovery::json(Recovery::runtime(d->box)+"/publisher-warning.json",state,ignored,false);
    }
}
int Writer::peakQueue()const{std::lock_guard guard(d->mutex);return d->peak;}
}
