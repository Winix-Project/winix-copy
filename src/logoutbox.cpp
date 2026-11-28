// SPDX-License-Identifier: GPL-3.0-or-later
#include "logoutbox.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QStorageInfo>
#include <QUuid>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <unistd.h>

namespace WinixCopyLog::Recovery {
namespace {
QString digest(const QString &value) {return QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(),QCryptographicHash::Sha256).toHex());}
bool privateDirectory(const QString &folder,QString &error) {
    QStringList created;auto parent=folder;
    while(!QFileInfo::exists(parent)){created.append(parent);const auto next=QFileInfo(parent).absolutePath();if(next==parent)break;parent=next;}
    if(!QDir().mkpath(folder)){error="Cannot create the local log recovery directory: "+folder;return false;}
    struct stat info;
    if(::lstat(QFile::encodeName(folder).constData(),&info)||!S_ISDIR(info.st_mode)||info.st_uid!=getuid()){
        error="Unsafe log recovery directory: "+folder;return false;
    }
    if((info.st_mode&0777)!=0700&&::chmod(QFile::encodeName(folder).constData(),0700)){error=QString::fromLocal8Bit(std::strerror(errno));return false;}
    for(const auto &directory:created){
        const int fd=::open(QFile::encodeName(QFileInfo(directory).absolutePath()).constData(),O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
        const bool ok=fd>=0&&::fsync(fd)==0;if(fd>=0)::close(fd);
        if(!ok){error="Cannot persist creation of the local recovery directory.";return false;}
    }
    return true;
}
}
QString root() {
    const auto configured=qEnvironmentVariable("WINIXCOPY_LOG_RECOVERY_DIRECTORY");
    if(!configured.isEmpty())return QDir::isAbsolutePath(configured)?QDir::cleanPath(configured):QString();
    auto state=qEnvironmentVariable("WINIXEXPLORER_DESKTOP_STATE_HOME",qEnvironmentVariable("XDG_STATE_HOME"));
    if(state.isEmpty()||!QDir::isAbsolutePath(state))state=QDir::homePath()+"/.local/state";
    return state+"/winixcopy/log-recovery";
}
QString path(const QString &database) {return root()+"/"+digest(QFileInfo(database).absoluteFilePath());}
QString runtime(const QString &outbox) {
    auto base=QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if(base.isEmpty())base=root()+"/.runtime";
    return base+"/winixcopy-log-recovery/"+digest(QFileInfo(outbox).absolutePath())+"/"+QFileInfo(outbox).fileName();
}
QString volume(const QString &file) {
    const QStorageInfo storage(QFileInfo(file).absolutePath());
    const auto device=QString::fromLocal8Bit(storage.device());
    if(device.startsWith("/dev/")){
        const auto canonical=QFileInfo(device).canonicalFilePath();
        const QDir uuids("/dev/disk/by-uuid");
        for(const auto &entry:uuids.entryInfoList(QDir::Files|QDir::System))
            if(entry.canonicalFilePath()==canonical)return "uuid:"+entry.fileName();
    }
    struct stat info;
    if(::stat(QFile::encodeName(QFileInfo(file).absolutePath()).constData(),&info))return {};
    return QString("device:%1;root:%2").arg(qulonglong(info.st_dev)).arg(storage.rootPath());
}
bool outcome(const Protocol::Event &e) {
    return e.type==Protocol::Result||e.type==Protocol::Subtree||
        (e.type==Protocol::Item&&e.state!="Pending"&&e.state!="Running"&&e.state!="Paused"&&e.state!="Waiting");
}
static bool writeAtomic(const QString &file,const QByteArray &data,QString &error,bool durable,bool createDirectory) {
    const auto folder=QFileInfo(file).absolutePath();
    if(createDirectory){
        if(!privateDirectory(folder,error))return false;
    }else{
        // Journal writes must never resurrect an operation removed by cleanup.
        struct stat info;
        if(::lstat(QFile::encodeName(folder).constData(),&info)
            ||!S_ISDIR(info.st_mode)||info.st_uid!=getuid()
            ||::lstat(QFile::encodeName(folder+"/manifest.json").constData(),&info)
            ||!S_ISREG(info.st_mode)||info.st_uid!=getuid()){
            error="The local recovery manifest is missing or unsafe; the operation directory was not recreated.";return false;
        }
    }
    QSaveFile output(file);output.setDirectWriteFallback(false);
    if(!output.open(QIODevice::WriteOnly)){error=output.errorString();return false;}
    output.setPermissions(QFile::ReadOwner|QFile::WriteOwner);
    if(output.write(data)!=data.size()||!output.flush()||(durable&&::fdatasync(output.handle()))){
        error=QString("Cannot persist recovery data: %1 (%2)").arg(output.errorString(),QString::fromLocal8Bit(std::strerror(errno)));return false;
    }
    if(!output.commit()){error=output.errorString();return false;}
    if(durable){
        const int fd=::open(QFile::encodeName(QFileInfo(file).absolutePath()).constData(),O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
        const bool ok=fd>=0&&::fsync(fd)==0;
        if(fd>=0)::close(fd);
        if(!ok){error="Cannot confirm durability of the recovery directory.";return false;}
    }
    return true;
}
bool atomic(const QString &file,const QByteArray &data,QString &error,bool durable) {return writeAtomic(file,data,error,durable,true);}
bool json(const QString &file,const QJsonObject &value,QString &error,bool durable) {return atomic(file,QJsonDocument(value).toJson(QJsonDocument::Compact),error,durable);}
QJsonObject readJson(const QString &file) {
    struct stat info;
    if(::lstat(QFile::encodeName(file).constData(),&info)||!S_ISREG(info.st_mode)||info.st_uid!=getuid()||info.st_size>1024*1024)return {};
    QFile input(file);if(!input.open(QIODevice::ReadOnly))return {};
    return QJsonDocument::fromJson(input.readAll()).object();
}
bool create(const QString &database,const QString &operation,const QString &scope,int &publisher,QString &error) {
    if(publisher>=0){error="The recovery publisher already owns a lease.";return false;}
    if(root().isEmpty()){error="The recovery directory must be absolute.";return false;}
    const auto box=path(database);
    if(QFileInfo::exists(box)){error="The recovery operation already exists.";return false;}
    if(!privateDirectory(box,error))return false;
    const int lease=::open(QFile::encodeName(box+"/publisher.lease").constData(),O_RDWR|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
    struct stat info;
    if(lease<0||::fstat(lease,&info)||!S_ISREG(info.st_mode)||info.st_uid!=getuid()
        ||info.st_nlink!=1||::flock(lease,LOCK_EX|LOCK_NB)){
        if(lease>=0)::close(lease);
        error="Cannot acquire the local recovery publisher lease.";return false;
    }
    const QJsonObject manifest{{"version",1},{"database",database},{"operation",operation},{"scope",scope},
        {"operation_id",QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"publisher",QString::number(QCoreApplication::applicationPid())},
        {"created",QString::number(QDateTime::currentMSecsSinceEpoch())},{"volume",volume(database)}};
    if(!json(box+"/manifest.json",manifest,error)){::close(lease);return false;}
    publisher=lease;return true;
}
bool append(const QString &outbox,const std::deque<Protocol::Event> &batch,QString &error) {
    const auto data=Protocol::batch(batch);
    if(data.isEmpty()){error="The recovery event batch exceeds its size limit.";return false;}
    const auto file=QString("/%1.batch").arg(batch.back().ticket,20,10,QLatin1Char('0'));
    return writeAtomic(outbox+file,QByteArray("WXOB1")+QCryptographicHash::hash(data,QCryptographicHash::Sha256)+data,error,true,false);
}
bool seal(const QString &outbox,quint64 ticket,qint64 results,QString &error) {
    const QJsonObject closed{{"ticket",QString::number(ticket)},{"results",QString::number(results)}};
    return writeAtomic(outbox+"/closed.json",QJsonDocument(closed).toJson(QJsonDocument::Compact),error,true,false);
}
bool readBatch(const QString &file,std::deque<Protocol::Event> &batch,QString &error) {
    batch.clear();struct stat info;
    if(::lstat(QFile::encodeName(file).constData(),&info)||!S_ISREG(info.st_mode)||info.st_uid!=getuid()||info.st_size>Protocol::maxFrame+41){error="Unsafe or oversized recovery batch.";return false;}
    QFile input(file);if(!input.open(QIODevice::ReadOnly)){error=input.errorString();return false;}
    const auto bytes=input.readAll(),data=bytes.mid(37);
    if(bytes.left(5)!="WXOB1"||bytes.mid(5,32)!=QCryptographicHash::hash(data,QCryptographicHash::Sha256)){error="Recovery batch checksum mismatch; original data retained.";return false;}
    QDataStream stream(data);stream.setVersion(QDataStream::Qt_6_0);quint32 size=0,count=0;quint8 type=255;
    stream>>size>>type>>count;
    if(size!=data.size()-4||type!=Protocol::Batch||!count||count>1024){error="Invalid recovery batch.";return false;}
    quint64 previous=0;
    for(quint32 i=0;i<count;++i){Protocol::Event e;stream>>e;if(e.ticket<=previous){error="Non-monotonic recovery tickets.";return false;}previous=e.ticket;batch.push_back(e);}
    if(stream.status()!=QDataStream::Ok||!stream.atEnd()){batch.clear();error="Truncated recovery batch.";return false;}
    return true;
}
QStringList batches(const QString &outbox) {return QDir(outbox).entryList({"*.batch"},QDir::Files,QDir::Name);}
QJsonObject status(const QString &database) {
    const auto box=path(database);
    auto result=readJson(runtime(box)+"/delivery.json");
    auto published=readJson(runtime(box)+"/published.json");
    const auto reconstructed=readJson(runtime(box)+"/reconstructed.json");
    if(reconstructed.value("ticket").toString().toULongLong()>published.value("ticket").toString().toULongLong())published=reconstructed;
    if(published.isEmpty())published=readJson(box+"/closed.json");
    const qint64 total=published.value("results").toString().toLongLong();
    const qint64 confirmed=result.value("confirmed_results").toString().toLongLong();
    result["unconfirmed"]=QString::number(qMax<qint64>(0,total-confirmed));
    result["retained"]=QFileInfo::exists(box+"/manifest.json");
    result["count_known"]=published.contains("results");
    const auto warning=readJson(runtime(box)+"/publisher-warning.json");
    if(!warning.isEmpty()){
        const bool unresolved=warning.value("local_failure").toBool()
            ||(warning.value("until_started").toBool()&&!result.contains("confirmed_ticket"))
            ||(warning.contains("target")&&result.value("confirmed_ticket").toString().toULongLong()<warning.value("target").toString().toULongLong());
        if(unresolved){
            if(result.value("error").toString().isEmpty())result["error"]=warning.value("error");
            result["local_failure"]=warning.value("local_failure");result["local_pending"]=warning.value("local_pending");
        }
    }
    return result;
}
void start() {
    const auto executable=Protocol::executable();
    if(executable.isEmpty()||root().isEmpty()||!QDir(root()).exists())return;
    QProcess service;service.setProgram(executable);service.setArguments({"--recovery-service",root()});
    service.setStandardInputFile(QProcess::nullDevice());service.setStandardOutputFile(QProcess::nullDevice());service.setStandardErrorFile(QProcess::nullDevice());
    service.startDetached();
}
}
