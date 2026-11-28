// SPDX-License-Identifier: LGPL-2.0-or-later
#include "capture.h"
#include "logsettings.h"
#include "listjob.h"
#include "statjob.h"
#include "kprotocolmanager.h"
#include <QDebug>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <sys/stat.h>
#include <cerrno>

namespace WinixCopyLog {
static QUrl child(QUrl root,const QString &name) { QString path=root.path();if(!path.endsWith('/'))path+='/';path+=name;root.setPath(path);return root; }
static QString kind(const KIO::UDSEntry &e) {return e.isLink()?"Symbolic link":(e.isDir()?"Directory":"File");}
static QJsonObject snapshot(const KIO::UDSEntry &entry) {
    QJsonObject value{{"version",1},{"origin","KIO listing"},{"kind",kind(entry)}};
    if(entry.contains(KIO::UDSEntry::UDS_SIZE))value["size"]=QString::number(entry.numberValue(KIO::UDSEntry::UDS_SIZE));
    if(entry.contains(KIO::UDSEntry::UDS_MODIFICATION_TIME))value["mtimeSeconds"]=QString::number(entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME));
    if(entry.isLink())value["linkTarget"]=entry.stringValue(KIO::UDSEntry::UDS_LINK_DEST);
    return value;
}
static QJsonObject localSnapshot(const QUrl &source) {
    if(!source.isLocalFile())return {};
    struct stat info{};
    if(::lstat(QFile::encodeName(source.toLocalFile()).constData(),&info)!=0)return {{"version",1},{"origin","lstat"},{"available",false},{"error",errno}};
    return {{"version",1},{"origin","lstat"},{"available",true},
        {"device",QString::number(qulonglong(info.st_dev))},{"inode",QString::number(qulonglong(info.st_ino))},
        {"size",QString::number(qlonglong(info.st_size))},{"mode",QString::number(info.st_mode)},
        {"mtimeSeconds",QString::number(qlonglong(info.st_mtim.tv_sec))},{"mtimeNanoseconds",QString::number(info.st_mtim.tv_nsec)},
        {"ctimeSeconds",QString::number(qlonglong(info.st_ctim.tv_sec))},{"ctimeNanoseconds",QString::number(info.st_ctim.tv_nsec)}};
}
// Redact display URLs without merging distinct download URLs whose query differs.
static QString identity(const QUrl &url){return QString::fromLatin1(QCryptographicHash::hash(url.adjusted(QUrl::RemovePassword|QUrl::RemoveFragment|QUrl::StripTrailingSlash).toEncoded(),QCryptographicHash::Sha256).toHex());}
static thread_local int suppressed=0;
Capture::Suppress::Suppress(){++suppressed;}
Capture::Suppress::~Suppress(){--suppressed;}
bool Capture::enabled(){return !suppressed&&qEnvironmentVariable("WINIXCOPY_LOG_ENABLED")!=QLatin1String("0")&&WinixCopyLog::settings().enabled;}
static QString operation(KIO::CopyJob *job,KIO::CopyJob::CopyMode mode,bool asMethod){
    if(mode==KIO::CopyJob::Link)return QStringLiteral("Link");
    if(mode!=KIO::CopyJob::Move)return QStringLiteral("Copy");
    if(job->destUrl().scheme()=="trash")return QStringLiteral("Trash");
    const auto sources=job->srcUrls();
    if(!sources.isEmpty()&&sources[0].scheme()=="trash")return QStringLiteral("Restore");
    if(asMethod&&sources.size()==1&&sources[0].adjusted(QUrl::RemoveFilename)==job->destUrl().adjusted(QUrl::RemoveFilename))return QStringLiteral("Rename");
    return QStringLiteral("Move");
}
Capture::Capture(KIO::CopyJob *job,KIO::CopyJob::CopyMode mode,bool asMethod):Capture(job,operation(job,mode,asMethod),mode!=KIO::CopyJob::Link){
    connect(job,&KIO::CopyJob::copyingDone,this,[this](KIO::Job*,const QUrl&s,const QUrl&t,const QDateTime&,bool dir,bool renamed){completed(s,t,dir,renamed);});
    connect(job,&KIO::CopyJob::copyingLinkDone,this,[this](KIO::Job*,const QUrl&s,const QString&,const QUrl&t){completed(s,t,false,false);});
    connect(job,&KIO::CopyJob::renamed,this,[this](KIO::Job*,const QUrl&s,const QUrl&t){m_writer->renameDestination(safeUrl(s),safeUrl(t));});
}
Capture::Capture(KJob *job,const QString &operation,bool recursive):QObject(job),m_job(job),m_operation(operation),m_recursive(recursive),m_strict(qEnvironmentVariableIntValue("WINIXCOPY_LOG_STOP_ON_FAILURE")!=0){
    m_writer=std::make_unique<Writer>(operation);
    job->setProperty("winixcopyLogPath",m_writer->path());
    connect(job,&KJob::finished,this,[this]{finish();});
    connect(job,&KJob::suspended,this,[this]{if(!m_current.isEmpty())m_writer->item(safeUrl(m_current),safeUrl(m_currentDestination),{},-1,"Paused",{},0,identity(m_current));});
    connect(job,&KJob::resumed,this,[this]{if(!m_current.isEmpty())m_writer->item(safeUrl(m_current),safeUrl(m_currentDestination),{},-1,"Running",{},0,identity(m_current));});
    m_health.setInterval(100);
    connect(&m_health,&QTimer::timeout,this,[this]{if(!healthy()&&m_strict&&!m_finished)m_job->kill(KJob::EmitResult);});
    m_health.start();
}
QUrl Capture::destinationFor(const QUrl &source)const{return m_targets.value(safeUrl(source));}
Capture::~Capture(){
    if(m_inventory){m_inventory->disconnect(this);m_inventory->kill(KJob::Quietly);}
    if(!m_finished)m_writer->finish(-1,"The originating operation ended without a confirmed result.");
}
bool Capture::healthy(){
    const QString error=m_writer->error();
    if(error.isEmpty()){
        if(m_reported){m_reported=false;m_job->setProperty("winixcopyLogError",QString());}
        return true;
    }
    if(!m_reported){
        m_reported=true;
        const QString message="File log incomplete: "+error;
        m_job->setProperty("winixcopyLogError",message);
        qWarning().noquote()<<"WinixCopy:"<<message;
        auto call=QDBusMessage::createMethodCall("org.winix.Copy","/WinixCopy","org.winix.Copy1","LoggingFailure");
        call<<m_writer->path()<<message;QDBusConnection::sessionBus().asyncCall(call,1000);
    }
    return false;
}
bool Capture::prepare(const QList<QUrl>&sources,const QUrl&destination,bool asMethod,std::function<void()>ready,const QJsonObject &options){
    if(m_prepared)return true;
    if(m_preparing)return false;
    m_preparing=true;m_sources=sources;
    // DeleteJob already owns a mutable iterator into its list. Do not leave
    // that list shared and trigger a detach when the native code resumes.
    m_sources.detach();m_destination=destination;m_asMethod=asMethod;m_ready=std::move(ready);
    QJsonArray roots;for(const auto &source:sources)roots.append(safeUrl(source));
    m_writer->plan({{"version",1},{"engine","KIO"},{"operation",m_operation},{"sources",roots},
        {"destination",safeUrl(destination)},{"asMethod",asMethod},{"recursive",m_recursive},
        {"options",options},{"optionsCaptured",!options.isEmpty()},
        {"resumeImplemented",false},{"verificationImplemented",false}});
    if(!healthy()&&m_strict){
        // A known logging failure before native I/O can honor strict policy
        // immediately. Later failures cannot undo files already transferred.
        m_prepared=true;m_preparing=false;
        QTimer::singleShot(0,m_job,[job=m_job]{job->kill(KJob::EmitResult);});return false;
    }
    if(!m_writer->accepting()) {m_prepared=true;m_preparing=false;return true;}
    if(destination.isEmpty()){next();return false;}
    auto *stat=KIO::stat(destination,KIO::HideProgressInfo);m_inventory=stat;stat->setUiDelegate(nullptr);
    connect(stat,&KJob::result,this,[this,stat]{m_destinationDirectory=!stat->error()&&stat->statResult().isDir();m_inventory=nullptr;next();});
    return false;
}
void Capture::next(){
    if(m_finished)return;
    if(m_index>=m_sources.size()||!m_writer->accepting()){
        m_writer->persist();m_prepared=true;m_preparing=false;QTimer::singleShot(0,this,[this]{if(!m_finished)m_ready();});return;
    }
    const QUrl source=m_sources.at(m_index++);
    QUrl target=m_destinationDirectory&&!m_asMethod?child(m_destination,source.fileName()):m_destination;
    discover(source,target,{},-1);
    auto *stat=KIO::stat(source,KIO::HideProgressInfo);m_inventory=stat;stat->setUiDelegate(nullptr);
    connect(stat,&KJob::result,this,[this,stat,source,target]() mutable {
        m_inventory=nullptr;
        if(stat->error()){
            // Some download-only protocols cannot stat; the native copy result
            // still confirms their single root item. Listing failures are explicit.
            if(stat->error()==KIO::ERR_DOES_NOT_EXIST)sourceError(source,stat->errorString(),stat->error());
            else if(KProtocolManager::supportsListing(source))inventoryError(source,stat->errorString());
            next();return;
        }
        const auto entry=stat->statResult();
        if(m_operation=="Restore"&&source.scheme()=="trash"){
            const auto original=entry.stringValue(KIO::UDSEntry::UDS_EXTRA);
            if(!original.isEmpty())target=QUrl::fromLocalFile(original);
        }
        m_targets.insert(safeUrl(source),target);
        discover(source,target,kind(entry),entry.contains(KIO::UDSEntry::UDS_SIZE)?qint64(entry.numberValue(KIO::UDSEntry::UDS_SIZE)):-1,snapshot(entry));
        if(!entry.isDir()||entry.isLink()||!m_recursive){next();return;}
        auto *list=KIO::listRecursive(source,KIO::HideProgressInfo);m_inventory=list;list->setUiDelegate(nullptr);
        connect(list,&KIO::ListJob::entries,this,[this,source,target](KIO::Job*,const KIO::UDSEntryList&entries){
            for(const auto&e:entries){
                const auto name=e.stringValue(KIO::UDSEntry::UDS_NAME);
                if(name=="."||name==".."||name.isEmpty())continue;
                // UDS_NAME is relative to the recursive root, including parents.
                discover(child(source,name),target.isEmpty()?QUrl():child(target,name),kind(e),e.contains(KIO::UDSEntry::UDS_SIZE)?qint64(e.numberValue(KIO::UDSEntry::UDS_SIZE)):-1,snapshot(e));
            }
        });
        connect(list,&KIO::ListJob::subError,this,[this](KIO::ListJob*,KIO::ListJob*sub){inventoryError(sub->url(),sub->errorString());});
        connect(list,&KJob::result,this,[this,list,source]{m_inventory=nullptr;if(list->error())inventoryError(source,list->errorString());next();});
    });
}
void Capture::discover(const QUrl&s,const QUrl&t,const QString&k,qint64 size,const QJsonObject &snapshot){m_writer->inventory(safeUrl(s),safeUrl(t),k,size,identity(s),snapshot);}
void Capture::start(const QUrl&s,const QUrl&t,const QString&k,qint64 size,bool overwrite){
    m_current=s;m_currentDestination=t;
    m_writer->begin(safeUrl(s),safeUrl(t),k,size,overwrite?"Replacing an existing destination":"",identity(s),localSnapshot(s));
}
void Capture::completed(const QUrl&s,const QUrl&t,bool dir,bool renamed){
    if(renamed){
        // The preflight inventory includes all children of an atomic rename.
        const QString detail=m_operation=="Delete"?QStringLiteral("Native directory/subtree deletion confirmed"):
            (m_operation=="Rename"?QStringLiteral("Renamed with its containing item"):QStringLiteral("Moved with its containing item (atomic rename)"));
        m_writer->subtree(safeUrl(s),safeUrl(t),"Completed",detail);
    }else{
        const bool directoryReady=dir&&(m_operation=="Copy"||m_operation=="Move");
        m_writer->result(safeUrl(s),safeUrl(t),dir?"Directory":"","Completed",directoryReady?"Directory created or merged; its contents are handled separately.":"",0,identity(s),directoryReady?"Prepare directory":"",directoryReady?"Ready":"");
    }
    if(s==m_current)m_current=QUrl();
}
void Capture::skipped(const QUrl&s,bool dir,const QString &reason){
    const auto detail=reason.isEmpty()?QStringLiteral("Skipped by the originating application's conflict policy"):reason;
    // KIO's skip list also accepts destination prefixes (e.g. a mkdir
    // conflict). Resolve that active target to its observed source attempt.
    const QUrl source=!m_current.isEmpty()&&s==m_currentDestination?m_current:s;
    if(dir)m_writer->subtree(safeUrl(source),{},"Skipped",detail);
    else m_writer->item(safeUrl(source),{},{},-1,"Skipped",detail,0,identity(source));
}
void Capture::inventoryError(const QUrl&s,const QString&reason){
    m_writer->item(safeUrl(s),{},{},-1,"Unconfirmed",reason,0,identity(s));
    m_writer->incomplete("Inventory incomplete: "+reason);
}
void Capture::cleanupError(const QUrl&s,const QString&reason,int code){m_writer->result(safeUrl(s),{},"Directory",code==KIO::ERR_USER_CANCELED?"Cancelled":"Failed",reason,code,identity(s),"Remove source directory");}
void Capture::cleanupDone(const QUrl&s){m_writer->result(safeUrl(s),{},"Directory","Completed","Native move confirmed removal of the source directory.",0,identity(s),"Remove source directory","Removed");}
void Capture::sourceError(const QUrl&s,const QString&reason,int code){m_writer->item(safeUrl(s),{},{},-1,code==KIO::ERR_USER_CANCELED?"Cancelled":"Failed",reason,code,identity(s));}
void Capture::finish(){
    if(m_finished)return;
    m_finished=true;m_health.stop();
    if(m_inventory){m_inventory->disconnect(this);m_inventory->kill(KJob::Quietly);m_inventory=nullptr;m_writer->incomplete("Cancelled before the source inventory was complete.");}
    const int code=m_job->error();m_writer->finish(code,code?m_job->errorString():QString());healthy();
}
}
