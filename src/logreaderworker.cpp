// SPDX-License-Identifier: GPL-3.0-or-later
#include "logprotocol.h"
#include "logaccess.h"
#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QRegularExpression>
#include <cerrno>
#include <map>
#include <unistd.h>
using namespace WinixCopyLog::Protocol;
namespace {
bool transfer(int fd,char *bytes,qint64 size,bool output) {
    while(size>0) {
        const auto n=output?::write(fd,bytes,size) : ::read(fd,bytes,size);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return false;
        bytes+=n;size-=n;
    }return true;
}
bool response(bool ok,const QString &error={},quint64 cursor=0,const QList<QVariantList> &rows={},bool done=true) {
    QByteArray payload;QDataStream s(&payload,QIODevice::WriteOnly);s.setVersion(QDataStream::Qt_6_0);
    s<<magic<<version<<ok<<error<<cursor<<rows<<done;auto data=frame(payload);
    return !data.isEmpty()&&transfer(STDOUT_FILENO,data.data(),data.size(),true);
}
struct Cursor {QSqlQuery query;QVariantList pending;};
QList<QVariantList> chunk(Cursor &cursor,bool &done,QString &error) {
    auto &q=cursor.query;
    QList<QVariantList> rows;done=false;const int columns=q.record().count();
    qint64 bytes=0;
    for(int i=0;i<128;++i) {
        QVariantList row=std::move(cursor.pending);
        cursor.pending.clear();
        if(row.isEmpty()){
            if(!q.next()){done=true;error=q.lastError().text();break;}
            for(int c=0;c<columns;++c)row.append(q.value(c));
        }
        QByteArray encoded;QDataStream stream(&encoded,QIODevice::WriteOnly);
        stream.setVersion(QDataStream::Qt_6_0);stream<<row;
        if(encoded.size()>maxFrame-1024){done=true;error="A log row exceeds the reader reply size limit.";return {};}
        // Bound normal replies by bytes as well as rows. Preserve the row
        // already fetched from SQLite so the next chunk cannot skip it.
        if(!rows.isEmpty()&&bytes+encoded.size()>1024*1024){cursor.pending=std::move(row);break;}
        bytes+=encoded.size();rows.append(std::move(row));
    }return rows;
}
}
int runLogReader(const QString &path,const QString &options) {
    WinixCopyLog::AccessLock access;
    if (!access.acquire(path)) { response(false, "The log is being cleaned or its access lock is unavailable."); return 1; }
    auto db=QSqlDatabase::addDatabase("QSQLITE","winixcopy-isolated-reader");db.setDatabaseName(path);
    // The caller cannot turn this helper into a database writer.
    int timeout=100;
    for(const auto &option:options.split(';'))if(option.startsWith("QSQLITE_BUSY_TIMEOUT=")){
        bool ok=false;const auto value=option.section('=',1).toInt(&ok);
        if(ok&&value>=0&&value<=5000)timeout=value;
    }
    db.setConnectOptions(QString("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=%1").arg(timeout));
    if(!db.open()) {response(false,db.lastError().text());return 1;}
    QSqlQuery policy(db);
    if(!policy.exec("PRAGMA query_only=ON")){response(false,policy.lastError().text());return 1;}
    policy.finish();
    if(!response(true))return 1;
    std::map<quint64,Cursor> cursors;quint64 serial=0;
    for(;;) {
        QByteArray header(4,Qt::Uninitialized);
        if(!transfer(STDIN_FILENO,header.data(),4,false))break;
        QDataStream h(header);h.setVersion(QDataStream::Qt_6_0);quint32 size=0;h>>size;
        if(!size||size>maxFrame)break;
        QByteArray data(size,Qt::Uninitialized);if(!transfer(STDIN_FILENO,data.data(),size,false))break;
        QDataStream s(data);s.setVersion(QDataStream::Qt_6_0);quint8 kind=255;s>>kind;
        if(kind==Execute) {
            QString sql;QVariantList values;s>>sql>>values;
            if(s.status()!=QDataStream::Ok||!s.atEnd()||cursors.size()>=16)break;
            // Keep the RPC limited to data reads, including temporary schemas
            // and PRAGMA side effects that a read-only main DB alone permits.
            // The UI needs SELECT and this one schema-inspection pragma.
            static const QRegularExpression select("^SELECT\\s",QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression schema("^PRAGMA\\s+table_info\\(meta\\)\\s*;?$",QRegularExpression::CaseInsensitiveOption);
            const auto statement=sql.trimmed();
            if(!select.match(statement).hasMatch()&&!schema.match(statement).hasMatch()){
                if(!response(false,"Only log SELECT queries and meta schema inspection are allowed."))break;
                continue;
            }
            QSqlQuery q(db);q.setForwardOnly(true);bool ok;
            if(values.isEmpty())ok=q.exec(sql);
            else {ok=q.prepare(sql);for(const auto &value:values)q.addBindValue(value);if(ok)ok=q.exec();}
            if(!ok) {if(!response(false,q.lastError().text()))break;continue;}
            Cursor cursor{std::move(q),{}};bool done=true;QString error;
            auto rows=cursor.query.isSelect()?chunk(cursor,done,error):QList<QVariantList>();
            if(!error.isEmpty()) {if(!response(false,error))break;continue;}
            const quint64 id=done?0:++serial;
            if(id)cursors.emplace(id,std::move(cursor));else cursor.query.finish();
            if(!response(true,{},id,rows,done))break;
        }else if(kind==Fetch||kind==Release) {
            quint64 id=0;s>>id;if(s.status()!=QDataStream::Ok||!s.atEnd())break;
            auto found=cursors.find(id);
            if(found==cursors.end()){if(!response(false,"The isolated reader cursor is no longer available."))break;continue;}
            if(kind==Release){found->second.query.finish();cursors.erase(found);if(!response(true))break;continue;}
            bool done=false;QString error;auto rows=chunk(found->second,done,error);
            if(done){found->second.query.finish();cursors.erase(found);}
            if(!response(error.isEmpty(),error,done?0:id,rows,done))break;
        }else {
            if(!s.atEnd()||(kind!=Begin&&kind!=Commit&&kind!=Rollback))break;
            const bool ok=kind==Begin?db.transaction():(kind==Commit?db.commit():db.rollback());
            if(!response(ok,ok?QString():db.lastError().text()))break;
        }
    }
    cursors.clear();db.close();return 0;
}
