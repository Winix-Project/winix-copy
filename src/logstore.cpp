// SPDX-License-Identifier: GPL-3.0-or-later
#include "logstore.h"
#include "logoutbox.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QUuid>
#include <QUrl>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace WinixCopyLog {
using namespace Protocol;
namespace {
// Columns returned by the inventory UPSERT, also used for result snapshots.
enum ItemField { Id, Name, Source, Destination, Size, Kind, State, Detail, Started, Finished, Revision, Snapshot };
constexpr auto itemFields = "id,name,source,destination,size,kind,state,detail,started,finished,source_revision,source_snapshot";
bool active(const QString &state) { return state=="Running"||state=="Waiting"||state=="Paused"; }
QString json(const QJsonObject &value) { return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact)); }
QString text(const QString &value) { return value.isNull()?QStringLiteral(""):value; }
}
LogStore::~LogStore() { if(m_lease>=0)::close(m_lease); }
bool LogStore::run(QSqlQuery &query) {
    if(query.exec())return true;
    sqlError(query.lastError());
    return false;
}
bool LogStore::exec(const QString &sql) {
    QSqlQuery query(m_db);if(query.exec(sql))return true;
    sqlError(query.lastError());
    return false;
}
void LogStore::sqlError(const QSqlError &error) {
    if(failure.isEmpty())failure=error.text();
    m_errorCode=error.nativeErrorCode().toInt()&255;
}
bool LogStore::open(const QString &filename,const QString &operation,const QString &scope,qint64 publisherPid,const QString &operationId,qint64 created) {
    m_operation=operation;m_scope=scope;
    if(!m_access.acquire(filename)){failure="The log is being cleaned or its access lock is unavailable.";return false;}
    m_lease=::open(QFile::encodeName(filename+".lease").constData(),O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
    struct stat leaseInfo;
    if(m_lease<0||::fstat(m_lease,&leaseInfo)||!S_ISREG(leaseInfo.st_mode)||leaseInfo.st_uid!=getuid()||leaseInfo.st_nlink!=1||flock(m_lease,LOCK_EX|LOCK_NB)!=0){failure="The log writer lease is unavailable or unsafe: "+QString::fromLocal8Bit(std::strerror(errno));return false;}
    m_db=QSqlDatabase::addDatabase("QSQLITE","winixcopy-isolated-writer");
    m_db.setDatabaseName(filename);m_db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=1000");
    if(!m_db.open()){sqlError(m_db.lastError());return false;}
    bool existing=false;
    if(!operationId.isEmpty()){
        QSqlQuery check(m_db);
        if(!check.exec("SELECT name FROM sqlite_master WHERE type='table' AND name='meta'")){sqlError(check.lastError());return false;}
        existing=check.next();check.finish();
        if(existing){
            if(!check.exec("SELECT operation_id,version,active FROM meta WHERE id=1")||!check.next()){failure="Incomplete recovery schema; outbox retained.";return false;}
            if(check.value(0).toString()!=operationId||check.value(1).toInt()!=8){failure="The target log belongs to a different operation or schema; outbox retained.";return false;}
            stopped=!check.value(2).toBool();
        }
    }
    const QStringList schema{
        "PRAGMA journal_mode=WAL","PRAGMA synchronous=FULL","PRAGMA foreign_keys=ON","PRAGMA cache_size=-4096",
        "CREATE TABLE meta (id INTEGER PRIMARY KEY CHECK(id=1),version INTEGER,operation TEXT,pid INTEGER,created INTEGER,active INTEGER,complete INTEGER,inventory_complete INTEGER,count INTEGER DEFAULT 0,completed INTEGER DEFAULT 0,failed INTEGER DEFAULT 0,revision INTEGER DEFAULT 0,error INTEGER DEFAULT 0,message TEXT DEFAULT '',scope TEXT DEFAULT 'items',ended INTEGER DEFAULT 0,last_activity INTEGER DEFAULT 0,operation_id TEXT NOT NULL,result_count INTEGER NOT NULL DEFAULT 0,plan_version INTEGER NOT NULL DEFAULT 0,plan_json TEXT NOT NULL DEFAULT '{}',termination TEXT NOT NULL DEFAULT 'active')",
        "CREATE TABLE items (id INTEGER PRIMARY KEY,updated INTEGER,operation TEXT,name TEXT,size INTEGER,state TEXT,detail TEXT,source TEXT,identity TEXT UNIQUE,destination TEXT,kind TEXT,started INTEGER,finished INTEGER,error INTEGER,priority INTEGER,activity INTEGER,source_revision INTEGER NOT NULL DEFAULT 1,source_snapshot TEXT NOT NULL DEFAULT '{}')",
        "CREATE INDEX source_index ON items(source)","CREATE INDEX destination_index ON items(destination)",
        "CREATE TABLE attempts (id INTEGER PRIMARY KEY,item_id INTEGER NOT NULL REFERENCES items(id),number INTEGER NOT NULL,action TEXT NOT NULL,state TEXT NOT NULL,source_revision INTEGER NOT NULL,source_snapshot TEXT NOT NULL,source TEXT NOT NULL,destination TEXT NOT NULL,started INTEGER,finished INTEGER,error INTEGER NOT NULL DEFAULT 0,UNIQUE(item_id,number))",
        "CREATE TABLE results (seq INTEGER PRIMARY KEY,item_id INTEGER REFERENCES items(id),attempt_id INTEGER UNIQUE REFERENCES attempts(id),updated INTEGER NOT NULL,operation TEXT NOT NULL,name TEXT NOT NULL,size INTEGER,state TEXT NOT NULL,detail TEXT NOT NULL,source TEXT NOT NULL,destination TEXT NOT NULL,kind TEXT NOT NULL,started INTEGER,finished INTEGER,error INTEGER NOT NULL,evidence_scope TEXT NOT NULL CHECK(evidence_scope IN ('item','subtree','operation')))",
        "CREATE TRIGGER item_count AFTER INSERT ON items BEGIN UPDATE meta SET count=count+1,completed=completed+(NEW.state='Completed'),failed=failed+(NEW.state='Failed') WHERE id=1; END",
        "CREATE TRIGGER completed_count AFTER UPDATE OF state ON items WHEN (OLD.state='Completed')!=(NEW.state='Completed') OR (OLD.state='Failed')!=(NEW.state='Failed') BEGIN UPDATE meta SET completed=completed+(NEW.state='Completed')-(OLD.state='Completed'),failed=failed+(NEW.state='Failed')-(OLD.state='Failed') WHERE id=1; END",
        "CREATE TRIGGER result_count AFTER INSERT ON results BEGIN UPDATE meta SET result_count=result_count+1 WHERE id=1; END",
        "CREATE TRIGGER results_immutable BEFORE UPDATE ON results BEGIN SELECT RAISE(ABORT,'Result history is immutable'); END",
        "CREATE TRIGGER results_no_delete BEFORE DELETE ON results BEGIN SELECT RAISE(ABORT,'Result history is immutable'); END"
    };
    // Publish a complete schema atomically and avoid a separate FULL sync for
    // every CREATE TABLE/index/trigger during operation startup.
    for(int i=0;i<4;++i)if(!exec(schema[i]))return false;
    if(!m_db.transaction()){failure=m_db.lastError().text();return false;}
    if(!existing)for(int i=4;i<schema.size();++i)if(!exec(schema[i])){m_db.rollback();return false;}
    if(!existing&&!operationId.isEmpty()){
        if(!exec("CREATE TABLE delivery_receipts(ticket INTEGER PRIMARY KEY,payload_hash BLOB NOT NULL,identity TEXT NOT NULL,result_event INTEGER NOT NULL,applied INTEGER NOT NULL CHECK(applied IN (0,1)),error TEXT NOT NULL)" )
           ||!exec("CREATE INDEX delivery_pending ON delivery_receipts(ticket) WHERE applied=0")
           ||!exec("CREATE TABLE delivery_meta(id INTEGER PRIMARY KEY CHECK(id=1),confirmed_results INTEGER NOT NULL DEFAULT 0,last_ticket INTEGER NOT NULL DEFAULT 0)")
           ||!exec("INSERT INTO delivery_meta(id) VALUES(1)")
           ||!exec("CREATE TRIGGER delivery_insert AFTER INSERT ON delivery_receipts BEGIN UPDATE delivery_meta SET confirmed_results=confirmed_results+NEW.result_event*NEW.applied,last_ticket=MAX(last_ticket,NEW.ticket) WHERE id=1; END")
           ||!exec("CREATE TRIGGER delivery_update AFTER UPDATE OF applied ON delivery_receipts BEGIN UPDATE delivery_meta SET confirmed_results=confirmed_results+NEW.result_event*(NEW.applied-OLD.applied) WHERE id=1; END")){m_db.rollback();return false;}
    }
    QSqlQuery meta(m_db);
    meta.prepare("INSERT INTO meta(id,version,operation,pid,created,active,complete,inventory_complete,scope,operation_id) VALUES(1,?,?,?, ?,1,0,1,?,?)");
    meta.addBindValue(operationId.isEmpty()?7:8);meta.addBindValue(operation);meta.addBindValue(publisherPid);meta.addBindValue(created>0?created:QDateTime::currentMSecsSinceEpoch());meta.addBindValue(scope);meta.addBindValue(operationId.isEmpty()?QUuid::createUuid().toString(QUuid::WithoutBraces):operationId);
    if(!existing&&!run(meta)){m_db.rollback();return false;}
    if(!m_db.commit()){failure=m_db.lastError().text();m_db.rollback();return false;}
    const QString upsertSql=QString(
        "INSERT INTO items(updated,operation,name,size,state,detail,source,identity,destination,kind,started,finished,error,priority,activity,source_snapshot) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(identity) DO UPDATE SET "
        "updated=CASE WHEN excluded.state='Pending' THEN items.updated ELSE excluded.updated END,name=excluded.name,source=CASE WHEN items.kind='Operation' AND excluded.source!='' THEN excluded.source ELSE items.source END,"
        "destination=CASE WHEN excluded.destination='' THEN items.destination ELSE excluded.destination END,size=CASE WHEN excluded.size>=0 THEN excluded.size ELSE items.size END,kind=CASE WHEN excluded.kind!='' THEN excluded.kind ELSE items.kind END,"
        "state=CASE WHEN excluded.state='Pending' THEN items.state ELSE excluded.state END,detail=CASE WHEN excluded.state='Pending' THEN items.detail WHEN excluded.detail!='' THEN excluded.detail WHEN items.priority=2 THEN items.detail ELSE '' END,"
        "started=CASE WHEN excluded.started IS NOT NULL AND items.priority!=2 THEN excluded.started ELSE COALESCE(items.started,excluded.started) END,finished=CASE WHEN excluded.priority=2 THEN NULL ELSE COALESCE(excluded.finished,items.finished) END,error=CASE WHEN excluded.state='Pending' THEN items.error ELSE excluded.error END,"
        "priority=CASE WHEN excluded.state='Pending' THEN items.priority ELSE excluded.priority END,activity=CASE WHEN excluded.state='Pending' THEN items.activity ELSE excluded.activity END,"
        "source_revision=items.source_revision+(excluded.source_snapshot!='{}' AND items.source_snapshot!='{}' AND excluded.source_snapshot!=items.source_snapshot),source_snapshot=CASE WHEN excluded.source_snapshot='{}' THEN items.source_snapshot ELSE excluded.source_snapshot END "
        "WHERE excluded.state!='Pending' OR excluded.name!=items.name OR (excluded.destination!='' AND excluded.destination!=items.destination) OR (excluded.kind!='' AND excluded.kind!=items.kind) OR (excluded.size>=0 AND excluded.size!=items.size) OR (excluded.source_snapshot!='{}' AND excluded.source_snapshot!=items.source_snapshot)");
    m_upsert=QSqlQuery(m_db);m_upsert.prepare(upsertSql+" RETURNING "+itemFields);
    m_inventory=QSqlQuery(m_db);m_inventory.prepare(upsertSql);
    m_attempt=QSqlQuery(m_db);m_attempt.prepare("SELECT id,state,action,error,destination,started FROM attempts WHERE item_id=? ORDER BY number DESC LIMIT 1");
    m_insertAttempt=QSqlQuery(m_db);m_insertAttempt.prepare("INSERT INTO attempts(item_id,number,action,state,source_revision,source_snapshot,source,destination,started,finished,error) VALUES(?,COALESCE((SELECT MAX(number) FROM attempts WHERE item_id=?),0)+1,?,?,?,?,?,?,?,?,?) RETURNING id");
    m_endAttempt=QSqlQuery(m_db);m_endAttempt.prepare("UPDATE attempts SET action=?,state=?,destination=?,finished=?,error=? WHERE id=?");
    m_result=QSqlQuery(m_db);m_result.prepare("INSERT INTO results(seq,item_id,attempt_id,updated,operation,name,size,state,detail,source,destination,kind,started,finished,error,evidence_scope) SELECT result_count+1,?,?,?,?,?,?,?,?,?,?,?,?,?,?,? FROM meta WHERE id=1");
    return true;
}
bool LogStore::appendResult(const QVariantList &item,qint64 attempt,const Event &event,const QString &action,const QString &state,const QString &scope) {
    const bool whole=item.isEmpty();
    const bool subtreeSubject=whole&&scope=="subtree"&&!event.source.isEmpty();
    const QList<QVariant> values{
        whole?QVariant():item[Id],attempt?QVariant(attempt):QVariant(),event.time,action,
        whole?QVariant(subtreeSubject?text(QUrl(event.source).fileName()):m_operation):item[Name],whole?QVariant(-1):item[Size],state,text(event.detail),
        whole?QVariant(subtreeSubject?text(event.source):QStringLiteral("")):item[Source],whole?QVariant(subtreeSubject?text(event.destination):QStringLiteral("")):item[Destination],
        whole?QVariant(subtreeSubject?QStringLiteral("Directory"):QStringLiteral("Operation")):item[Kind],whole?QVariant():item[Started],event.time,event.code,scope
    };
    for(int i=0;i<values.size();++i)m_result.bindValue(i,values[i]);
    return run(m_result);
}
bool LogStore::applyItem(Event event,const QString &snapshot,const QString &requestedAction,const QString &displayState,const QString &scope) {
    const bool pending=event.state=="Pending",running=active(event.state);
    const QString name=event.name.isEmpty()?QUrl(event.source).fileName(QUrl::FullyDecoded):event.name;
    const QList<QVariant> values{event.time,m_operation,text(name),event.size,event.state,text(event.detail),text(event.source),event.identity,text(event.destination),text(event.kind),running?QVariant(event.time):QVariant(),!pending&&!running?QVariant(event.time):QVariant(),event.code,running?2:(pending?0:1),QVariant::fromValue<qulonglong>(m_activity),snapshot.isEmpty()?QStringLiteral("{}"):snapshot};
    // Inventory does not need a RETURNING materialization. Native discovery
    // often repeats preflight metadata; the UPSERT skips identical Pending rows.
    auto &upsert=pending?m_inventory:m_upsert;
    for(int i=0;i<values.size();++i)upsert.bindValue(i,values[i]);
    if(pending)return run(upsert);
    if(!run(m_upsert)||!m_upsert.next())return false;
    QVariantList item;for(int i=0;i<12;++i)item<<m_upsert.value(i);m_upsert.finish();
    return recordOutcome(item,event,requestedAction,displayState,scope);
}
bool LogStore::recordOutcome(QVariantList item,const Event &event,const QString &requestedAction,const QString &displayState,const QString &scope) {
    const bool running=active(event.state);
    const qint64 key=item[Id].toLongLong();
    const QString action=!requestedAction.isEmpty()?requestedAction:
        (scope=="item"&&item[Kind].toString()=="Directory"&&(m_operation=="Copy"||m_operation=="Move")?QStringLiteral("Prepare directory"):m_operation);
    qint64 attempt=0;QString previous,previousAction,previousDestination;int previousError=0;QVariant began;
    if(const auto *cached=m_attemptCache.object(key)){
        attempt=cached->id;previous=cached->state;previousAction=cached->action;previousError=cached->error;previousDestination=cached->destination;began=cached->started;
    }else{
        m_attempt.bindValue(0,item[Id]);if(!run(m_attempt))return false;
        if(m_attempt.next()){attempt=m_attempt.value(0).toLongLong();previous=m_attempt.value(1).toString();previousAction=m_attempt.value(2).toString();previousError=m_attempt.value(3).toInt();previousDestination=m_attempt.value(4).toString();began=m_attempt.value(5);}m_attempt.finish();
    }
    // A repeated acknowledgement is not a new attempt. An explicit Running
    // transition after a terminal result creates the next attempt instead.
    if(!running&&previous==event.state&&previousAction==action&&previousError==event.code&&previousDestination==item[Destination].toString())return true;
    const bool created=!attempt||!active(previous);
    if(created){
        began=running?QVariant(event.time):QVariant();
        const QList<QVariant> insert{item[Id],item[Id],action,event.state,item[Revision],item[Snapshot],item[Source],item[Destination],running?QVariant(event.time):QVariant(),running?QVariant():QVariant(event.time),event.code};
        for(int i=0;i<insert.size();++i)m_insertAttempt.bindValue(i,insert[i]);
        if(!run(m_insertAttempt)||!m_insertAttempt.next())return false;
        attempt=m_insertAttempt.value(0).toLongLong();m_insertAttempt.finish();
    }
    if(running){
        if(!created&&(previous!=event.state||previousDestination!=item[Destination].toString())){
            QSqlQuery update(m_db);update.prepare("UPDATE attempts SET state=?,destination=? WHERE id=?");update.addBindValue(event.state);update.addBindValue(item[Destination]);update.addBindValue(attempt);if(!run(update))return false;
        }
        m_attemptCache.insert(key,new Attempt{attempt,event.state,action,item[Destination].toString(),event.code,began});return true;
    }
    const QList<QVariant> ended{action,event.state,item[Destination],event.time,event.code,attempt};
    if(!created){for(int i=0;i<ended.size();++i)m_endAttempt.bindValue(i,ended[i]);if(!run(m_endAttempt))return false;}
    m_attemptCache.insert(key,new Attempt{attempt,event.state,action,item[Destination].toString(),event.code,began});
    QString shown=displayState;
    if(shown.isEmpty())shown=action=="Prepare directory"&&event.state=="Completed"?QStringLiteral("Ready"):event.state;
    item[Started]=began;
    const QString label=action=="Prepare directory"||action=="Remove source directory"?QStringLiteral("Folder"):action;
    return appendResult(item,attempt,event,label,shown,scope);
}
bool LogStore::applySubtree(const Event &event) {
    QSqlQuery root(m_db);root.prepare(QString("SELECT %1 FROM items WHERE source=? ORDER BY id LIMIT 1").arg(itemFields));root.addBindValue(event.source);
    if(!run(root))return false;
    QVariantList item;if(root.next())for(int i=0;i<12;++i)item<<root.value(i);root.finish();
    // Child rows reflect the confirmed containing action. They do not become
    // fabricated individual execution events, and prior evidence is retained.
    const QString guard=event.state=="Skipped"?" AND priority IN (0,2)":(event.state=="Completed"?" AND state!='Completed'":"");
    QSqlQuery update(m_db);update.prepare("UPDATE items SET destination=CASE WHEN ?='' THEN destination ELSE ? || substr(source,?) END,state=?,detail=?,updated=?,finished=?,priority=1,activity=? WHERE (source=? OR (source>=? AND source<?))"+guard);
    const QList<QVariant> values{text(event.destination),text(event.destination),event.source.size()+1,event.state,text(event.detail),event.time,event.time,QVariant::fromValue<qulonglong>(m_activity),event.source,event.source+"/",event.source+"0"};
    for(int i=0;i<values.size();++i)update.bindValue(i,values[i]);
    if(!run(update))return false;
    // A containing result also resolves any open child attempts internally.
    QSqlQuery children(m_db);children.prepare("UPDATE attempts SET state=?,finished=? WHERE state IN ('Running','Waiting','Paused') AND item_id IN (SELECT id FROM items WHERE source>=? AND source<?)");
    children.addBindValue(event.state);children.addBindValue(event.time);children.addBindValue(event.source+"/");children.addBindValue(event.source+"0");if(!run(children))return false;
    m_attemptCache.clear();
    if(item.isEmpty())return appendResult({},0,event,m_operation,event.state,"subtree");
    if(!event.destination.isEmpty())item[Destination]=event.destination;
    return recordOutcome(item,event,m_operation,{},"subtree");
}
bool LogStore::finish(const Event &event) {
    QSqlQuery outstanding(m_db);if(!outstanding.exec("SELECT COUNT(*) FROM items WHERE priority IN (0,2)")){failure=outstanding.lastError().text();return false;}outstanding.next();const qint64 unconfirmed=outstanding.value(0).toLongLong();outstanding.finish();
    QSqlQuery query(m_db);
    query.prepare("UPDATE attempts SET state=?,finished=?,error=? WHERE state IN ('Running','Waiting','Paused')");
    query.addBindValue(event.code==1?"Cancelled":"Unconfirmed");query.addBindValue(event.time);query.addBindValue(event.code);if(!run(query))return false;
    query.prepare("UPDATE items SET state=CASE WHEN ?=0 OR ?<0 THEN 'Unconfirmed' WHEN priority=2 THEN ? ELSE 'Not processed' END,detail=CASE WHEN detail='' THEN ? ELSE detail END,finished=?,updated=?,error=CASE WHEN priority=2 THEN ? ELSE error END,priority=1 WHERE priority IN (0,2)");
    // A native job failure is an operation result. Without an item callback it
    // cannot establish the precise outcome of an item that was still active.
    query.addBindValue(event.code);query.addBindValue(event.code);query.addBindValue(event.code==1?"Cancelled":"Unconfirmed");query.addBindValue(text(event.detail));query.addBindValue(event.time);query.addBindValue(event.time);query.addBindValue(event.code);if(!run(query))return false;
    if(m_scope!="operation"&&(event.code!=0||unconfirmed)){
        Event summary=event;summary.detail=QString("Whole-operation result; %1 inventoried items had no individual final confirmation. %2").arg(unconfirmed).arg(event.detail).trimmed();
        const QString state=event.code<0||event.code==0?QStringLiteral("Unconfirmed"):(event.code==1?QStringLiteral("Cancelled"):QStringLiteral("Failed"));
        if(!appendResult({},0,summary,m_operation,state,"operation"))return false;
    }
    query.prepare("UPDATE meta SET active=0,ended=?,error=?,termination=?,message=CASE WHEN message='' THEN ? ELSE message END,complete=(?>=0 AND inventory_complete=1 AND NOT EXISTS(SELECT 1 FROM items WHERE state='Unconfirmed')) WHERE id=1");
    query.addBindValue(event.time);query.addBindValue(event.code);query.addBindValue(event.code<0?"unconfirmed":(event.code==0?"completed":(event.code==1?"cancelled":"failed")));query.addBindValue(text(event.detail));query.addBindValue(event.code);if(!run(query))return false;stopped=true;return true;
}
bool LogStore::applyEvent(Event event) {
    bool ok=true;
    if(event.type==Inventory||event.type==BeginAttempt||event.type==Result||event.type==Plan){
        QJsonParseError error;const auto payload=QJsonDocument::fromJson(event.detail.toUtf8(),&error);
        if(error.error!=QJsonParseError::NoError||!payload.isObject()){
            failure="Invalid structured log event.";m_recordError=true;return false;
        }
    }
    if(event.type==Item||event.type==Inventory||event.type==BeginAttempt||event.type==Result){
        QString snapshot,action,shown;
        if(event.type==Inventory){snapshot=event.detail;event.detail.clear();}
        else if(event.type==BeginAttempt||event.type==Result){const auto payload=QJsonDocument::fromJson(event.detail.toUtf8()).object();event.detail=payload.value("detail").toString();if(event.type==BeginAttempt)snapshot=json(payload.value("source").toObject());action=payload.value("action").toString();shown=payload.value("displayState").toString();}
        ok=applyItem(event,snapshot,action,shown);
    }else if(event.type==Subtree)ok=applySubtree(event);
    else if(event.type==Rename){
        QSqlQuery query(m_db);query.prepare("UPDATE items SET destination=? || substr(destination,?) WHERE destination=? OR (destination>=? AND destination<?)");query.addBindValue(event.destination);query.addBindValue(event.source.size()+1);query.addBindValue(event.source);query.addBindValue(event.source+"/");query.addBindValue(event.source+"0");ok=run(query);
    }else if(event.type==Plan){
        QSqlQuery query(m_db);query.prepare("UPDATE meta SET plan_version=1,plan_json=? WHERE id=1 AND plan_version=0");query.addBindValue(event.detail);ok=run(query);
    }else if(event.type==Incomplete){
        QSqlQuery query(m_db);query.prepare("UPDATE meta SET inventory_complete=0,message=? WHERE id=1");query.addBindValue(event.detail);ok=run(query);
    }else if(event.type==Finish)ok=finish(event);
    return ok;
}
bool LogStore::apply(const std::deque<Event> &batch) {
    if(!m_db.transaction()){failure=m_db.lastError().text();return false;}
    bool ok=true;
    for(auto event:batch){
        ++m_activity;
        ok=applyEvent(event);
        if(!ok)break;
    }
    if(ok){QSqlQuery query(m_db);query.prepare("UPDATE meta SET revision=revision+1,last_activity=? WHERE id=1");query.addBindValue(batch.back().time);ok=run(query);}
    if(ok&&!m_db.commit()){failure=m_db.lastError().text();ok=false;}
    if(!ok){m_db.rollback();m_attemptCache.clear();stopped=false;}return ok;
}
bool LogStore::deliver(const std::deque<Event> &batch) {
    failure.clear();m_errorCode=0;m_recordError=false;stopped=false;
    if(!m_db.transaction()){sqlError(m_db.lastError());return false;}
    auto rollback=[&]{m_db.rollback();m_attemptCache.clear();stopped=false;return false;};
    QSqlQuery cursor(m_db);if(!cursor.exec("SELECT last_ticket FROM delivery_meta WHERE id=1")||!cursor.next()){sqlError(cursor.lastError());return rollback();}
    quint64 seen=cursor.value(0).toULongLong();cursor.finish();bool changed=false;
    for(const auto &event:batch){
        QByteArray bytes;QDataStream encoded(&bytes,QIODevice::WriteOnly);encoded.setVersion(QDataStream::Qt_6_0);encoded<<event;
        const auto hash=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
        QSqlQuery receipt(m_db);receipt.prepare("SELECT payload_hash,applied FROM delivery_receipts WHERE ticket=?");receipt.addBindValue(QVariant::fromValue<qulonglong>(event.ticket));
        if(!run(receipt))return rollback();
        const bool known=receipt.next();
        if(known){
            if(receipt.value(0).toByteArray()!=hash){failure="A recovery ticket was reused with different content; originals retained.";return rollback();}
            if(receipt.value(1).toBool()){receipt.finish();if(event.type==Finish)stopped=true;continue;}
        }
        receipt.finish();
        if(!known){
            if(event.ticket!=seen+1){failure="Missing earlier journal events; remaining originals retained.";return rollback();}
            seen=event.ticket;
        }
        // A deferred item must retain its own causal order. Global operations
        // wait for every earlier hole; independent items can still be saved.
        const bool global=event.type==Finish||event.type==Subtree||event.type==Rename||event.type==Plan;
        const auto key=global?QStringLiteral("*"):event.identity;
        QSqlQuery dependency(m_db);dependency.prepare("SELECT 1 FROM delivery_receipts WHERE applied=0 AND ticket<? AND (?=1 OR identity=? OR identity='*') LIMIT 1");
        dependency.addBindValue(QVariant::fromValue<qulonglong>(event.ticket));dependency.addBindValue(global?1:0);dependency.addBindValue(key);
        if(!run(dependency))return rollback();
        const bool blocked=dependency.next();dependency.finish();
        QString eventError;
        if(blocked)eventError="Waiting for an earlier dependent event.";
        else{
            if(!exec("SAVEPOINT delivery_event"))return rollback();
            failure.clear();m_errorCode=0;m_recordError=false;m_activity=event.ticket;
            if(!applyEvent(event)){
                eventError=failure;
                // Only validation/constraint/size errors are record-local.
                // FULL, IOERR, BUSY, READONLY, CORRUPT and schema errors stop
                // this transaction and retain the complete batch for retry.
                const bool isolated=m_recordError||m_errorCode==19||m_errorCode==18;
                failure.clear();
                if(!isolated){failure=eventError;return rollback();}
                if(!exec("ROLLBACK TO delivery_event"))return rollback();
                m_attemptCache.clear();stopped=false;
            }
            if(!exec("RELEASE delivery_event"))return rollback();
        }
        QSqlQuery saved(m_db);saved.prepare("INSERT INTO delivery_receipts(ticket,payload_hash,identity,result_event,applied,error) VALUES(?,?,?,?,?,?) ON CONFLICT(ticket) DO UPDATE SET applied=excluded.applied,error=excluded.error");
        saved.addBindValue(QVariant::fromValue<qulonglong>(event.ticket));saved.addBindValue(hash);saved.addBindValue(key.isNull()?QStringLiteral(""):key);saved.addBindValue(Recovery::outcome(event)?1:0);saved.addBindValue(eventError.isEmpty()?1:0);saved.addBindValue(text(eventError));
        if(!run(saved))return rollback();
        changed=true;
    }
    if(changed){
        QSqlQuery revision(m_db);revision.prepare("UPDATE meta SET revision=revision+1,last_activity=? WHERE id=1");revision.addBindValue(QDateTime::currentMSecsSinceEpoch());
        if(!run(revision))return rollback();
    }
    if(!m_db.commit()){sqlError(m_db.lastError());return rollback();}
    return true;
}
QJsonObject LogStore::deliveryStatus() {
    QSqlQuery query(m_db);
    if(!query.exec("SELECT confirmed_results,last_ticket,COALESCE((SELECT MIN(ticket)-1 FROM delivery_receipts WHERE applied=0),last_ticket),(SELECT COUNT(*) FROM delivery_receipts WHERE applied=0),COALESCE((SELECT error FROM delivery_receipts WHERE applied=0 ORDER BY ticket LIMIT 1),'') FROM delivery_meta WHERE id=1")||!query.next())return {};
    return {{"confirmed_results",query.value(0).toString()},{"seen_ticket",query.value(1).toString()},
        {"confirmed_ticket",query.value(2).toString()},{"deferred",query.value(3).toString()},{"error",query.value(4).toString()}};
}
void LogStore::close(const QString &reason) {
    if(!reason.isEmpty()&&failure.isEmpty())failure=reason;
    if(m_db.isOpen()){
        QSqlQuery ended(m_db);ended.prepare("UPDATE meta SET ended=CASE WHEN ended>0 THEN ended ELSE ? END WHERE id=1");ended.addBindValue(QDateTime::currentMSecsSinceEpoch());ended.exec();ended.finish();
        if(!failure.isEmpty()){QSqlQuery query(m_db);query.prepare("UPDATE meta SET active=0,complete=0,error=-1,termination='unconfirmed',message=? WHERE id=1");query.addBindValue(failure);query.exec();}
        exec("PRAGMA wal_checkpoint(TRUNCATE)");
    }
    suspend();
}
void LogStore::suspend() {
    if(m_db.isOpen()){
        m_upsert=QSqlQuery();m_inventory=QSqlQuery();m_attempt=QSqlQuery();m_insertAttempt=QSqlQuery();m_endAttempt=QSqlQuery();m_result=QSqlQuery();m_attemptCache.clear();m_db.close();
    }
    const auto name=m_db.connectionName();m_db=QSqlDatabase();if(!name.isEmpty())QSqlDatabase::removeDatabase(name);
    if(m_lease>=0){::close(m_lease);m_lease=-1;}
}
}
