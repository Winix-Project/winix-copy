// SPDX-License-Identifier: GPL-3.0-or-later
#include "logreader.h"
#include "logprotocol.h"
#include <QElapsedTimer>
#include <QProcess>

using namespace WinixCopyLog::Protocol;
struct LogReadState {
    QProcess process;
    QString path,options,error;
    QByteArray incoming;
    bool opened=false;
    ~LogReadState() { close(); }
    void close() {
        if(process.state()!=QProcess::NotRunning) {
            process.closeWriteChannel();
            if(!process.waitForFinished(1000)) { process.kill(); process.waitForFinished(1000); }
        }
        opened=false; incoming.clear();
    }
    bool fail(const QString &message) { error=message; return false; }
    bool transportError() {
        const auto message=process.state()==QProcess::NotRunning
            ? QString("The isolated log reader stopped unexpectedly (%1 %2).").arg(process.exitStatus()==QProcess::CrashExit?"signal":"exit").arg(process.exitCode())
            : QString("The isolated log reader did not respond within five seconds.");
        close(); return fail(message);
    }
    bool receive(quint64 &cursor,QList<QVariantList> &rows,bool &done) {
        QElapsedTimer timer;timer.start();
        for(;;) {
            incoming+=process.readAllStandardOutput();process.readAllStandardError();
            if(incoming.size()>=4) {
                QDataStream header(incoming.left(4));header.setVersion(QDataStream::Qt_6_0);quint32 size=0;header>>size;
                if(!size||size>maxFrame) {close();return fail("Invalid reply from the isolated log reader.");}
                if(incoming.size()>=qsizetype(size)+4) {
                    const auto payload=incoming.mid(4,size);incoming.remove(0,size+4);
                    QDataStream s(payload);s.setVersion(QDataStream::Qt_6_0);quint32 tag=0;quint16 protocol=0;bool ok=false;QString message;
                    s>>tag>>protocol>>ok>>message>>cursor>>rows>>done;
                    if(s.status()!=QDataStream::Ok||!s.atEnd()||tag!=magic||protocol!=version) {close();return fail("Invalid data from the isolated log reader.");}
                    error=message;return ok;
                }
            }
            if(process.state()==QProcess::NotRunning)return transportError();
            const int remaining=5000-int(timer.elapsed());if(remaining<=0)return transportError();
            process.waitForReadyRead(remaining);
        }
    }
    bool request(const QByteArray &payload,quint64 &cursor,QList<QVariantList> &rows,bool &done) {
        if(!opened)return fail(error.isEmpty()?QString("The log reader is closed."):error);
        const auto data=frame(payload);
        if(data.isEmpty()||process.write(data)!=data.size())return transportError();
        QElapsedTimer timer;timer.start();
        while(process.bytesToWrite()>0) {
            const int remaining=5000-int(timer.elapsed());
            if(remaining<=0||!process.waitForBytesWritten(remaining))return transportError();
        }
        return receive(cursor,rows,done);
    }
    bool control(ReadRequest kind) {
        QByteArray payload;QDataStream s(&payload,QIODevice::WriteOnly);s.setVersion(QDataStream::Qt_6_0);s<<quint8(kind);
        quint64 cursor=0;QList<QVariantList> rows;bool done=true;return request(payload,cursor,rows,done);
    }
};
LogReadDatabase::LogReadDatabase() : d(std::make_shared<LogReadState>()) {}
void LogReadDatabase::setDatabaseName(const QString &path) {d->path=path;}
void LogReadDatabase::setConnectOptions(const QString &options) {d->options=options;}
bool LogReadDatabase::open() {
    d->close();d->error.clear();const auto program=executable();
    if(program.isEmpty()||!QFileInfo(program).isExecutable())return d->fail("The Winix Copy log-reader helper is missing or not executable.");
    d->process.start(program,{"--read-only",d->path,d->options});
    if(!d->process.waitForStarted(5000))return d->fail("Cannot start the isolated log reader: "+d->process.errorString());
    quint64 cursor=0;QList<QVariantList> rows;bool done=true;
    if(!d->receive(cursor,rows,done)) {d->close();return false;}
    d->opened=true;return true;
}
void LogReadDatabase::close() {d->close();}
bool LogReadDatabase::isOpen() const {return d->opened;}
bool LogReadDatabase::transaction() {return d->control(Begin);}
bool LogReadDatabase::commit() {return d->control(Commit);}
bool LogReadDatabase::rollback() {return d->control(Rollback);}
LogReadError LogReadDatabase::lastError() const {return LogReadError(d->error);}
LogReadQuery::LogReadQuery(const LogReadDatabase &db) : d(db.d) {}
LogReadQuery::~LogReadQuery() {finish();}
bool LogReadQuery::prepare(const QString &query) {finish();sql=query;bindings.clear();error.clear();return !sql.isEmpty();}
void LogReadQuery::bindValue(int index,const QVariant &value) {if(index<0)return;if(bindings.size()<=index)bindings.resize(index+1);bindings[index]=value;}
bool LogReadQuery::exec(const QString &query) {prepare(query);return exec();}
bool LogReadQuery::exec() {
    finish();error.clear();row=-1;done=true;
    QByteArray payload;QDataStream s(&payload,QIODevice::WriteOnly);s.setVersion(QDataStream::Qt_6_0);s<<quint8(Execute)<<sql<<bindings;
    const bool ok=d->request(payload,cursor,rows,done);if(!ok)error=d->error;return ok;
}
bool LogReadQuery::next() {
    if(++row<rows.size())return true;
    if(done||!cursor)return false;
    QByteArray payload;QDataStream s(&payload,QIODevice::WriteOnly);s.setVersion(QDataStream::Qt_6_0);s<<quint8(Fetch)<<cursor;
    rows.clear();row=0;
    if(!d->request(payload,cursor,rows,done)) {error=d->error;done=true;cursor=0;return false;}
    return !rows.isEmpty();
}
QVariant LogReadQuery::value(int column) const {return row>=0&&row<rows.size()&&column>=0&&column<rows[row].size()?rows[row][column]:QVariant();}
void LogReadQuery::finish() {
    if(cursor&&d->opened) {
        QByteArray payload;QDataStream s(&payload,QIODevice::WriteOnly);s.setVersion(QDataStream::Qt_6_0);s<<quint8(Release)<<cursor;
        quint64 ignored=0;QList<QVariantList> discarded;bool ended=true;
        if(!d->request(payload,ignored,discarded,ended))error=d->error;
    }
    cursor=0;rows.clear();row=-1;done=true;
}
