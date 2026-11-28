// SPDX-License-Identifier: GPL-3.0-or-later
#include "logprotocol.h"
#include "logstore.h"
#include "logaccess.h"
#include "logcleanup.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUrl>
#include <QVariant>
#include <QDateTime>
#include <cerrno>
#include <cstring>
#include <csignal>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

using namespace WinixCopyLog::Protocol;
namespace {
using SqlWriter = WinixCopyLog::LogStore;

bool readExact(int fd,char *data,qint64 size) {
    while (size > 0) {
        const auto n = ::read(fd,data,size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        data += n; size -= n;
    }
    return true;
}
bool send(const QByteArray &data) {
    static std::mutex outputMutex;
    const std::lock_guard guard(outputMutex);
    qint64 offset = 0;
    while (offset < data.size()) {
        const auto n = ::write(STDOUT_FILENO,data.constData()+offset,data.size()-offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        offset += n;
    }
    return true;
}
// SQLite remains confined to its original thread. A separate, opt-in pulse
// only reports that this helper is alive while that thread waits for durable
// I/O; it neither touches SQL nor acknowledges uncommitted work.
class WorkPulse {
public:
    WorkPulse() {
        if(qEnvironmentVariable(workingRepliesEnvironment)!="1")return;
        m_thread=std::thread([this]{
            std::unique_lock lock(m_mutex);
            while(!m_stopping){
                m_wake.wait(lock,[&]{return m_stopping||m_active;});
                if(m_stopping)break;
                const auto generation=m_generation;
                if(m_wake.wait_for(lock,std::chrono::seconds(1),[&]{return m_stopping||!m_active||m_generation!=generation;}))continue;
                // Keep this lock through send: end() must finish every pulse
                // before the normal acknowledgement is written to the pipe.
                if(!send(working(m_ticket)))return;
            }
        });
    }
    ~WorkPulse() {
        {const std::lock_guard guard(m_mutex);m_stopping=true;m_wake.notify_all();}
        if(m_thread.joinable())m_thread.join();
    }
    void begin(quint64 ticket) { const std::lock_guard guard(m_mutex);m_ticket=ticket;m_active=true;++m_generation;m_wake.notify_all(); }
    void end() { const std::lock_guard guard(m_mutex);m_active=false;++m_generation;m_wake.notify_all(); }
private:
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::thread m_thread;
    quint64 m_ticket=0,m_generation=0;
    bool m_active=false,m_stopping=false;
};
bool receive(QByteArray &payload) {
    QByteArray header(4,Qt::Uninitialized);
    if (!readExact(STDIN_FILENO,header.data(),header.size())) return false;
    QDataStream s(header); s.setVersion(QDataStream::Qt_6_0); quint32 size; s >> size;
    if (!size || size > maxFrame) return false;
    payload.resize(size); return readExact(STDIN_FILENO,payload.data(),size);
}
}
int runLogReader(const QString &path,const QString &options);
namespace WinixCopyLog {int runLogRecovery(const QString &box);int runRecoveryService(const QString &root);}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    // A file-size limit is a reportable SQL I/O failure inside this helper.
    std::signal(SIGXFSZ,SIG_IGN);
    // A dead publisher closes the reply pipe. Finish the incomplete log rather
    // than dying on SIGPIPE before the EOF/cleanup path can run.
    std::signal(SIGPIPE,SIG_IGN);
    const auto args = app.arguments();
    if(args.size()==3&&args[1]=="--recover")return WinixCopyLog::runLogRecovery(args[2]);
    if(args.size()==3&&args[1]=="--recovery-service")return WinixCopyLog::runRecoveryService(args[2]);
    if (args.size() >= 2 && args[1] == "--cleanup") return WinixCopyLog::runCleanup(args.mid(2));
    if(args.size()==4&&args[1]=="--read-only")return runLogReader(args[2],args[3]);
    if (args.size() != 5) return 2;
    const QFileInfo database(args[1]); bool pidOk = false;
    const qint64 publisherPid = args[4].toLongLong(&pidOk);
    if (!database.isAbsolute() || database.isSymLink() || !database.isFile() || !pidOk || publisherPid <= 0) return 2;
    SqlWriter writer;
    WorkPulse pulse;pulse.begin(0);
    if (!writer.open(args[1],args[2],args[3],publisherPid)) {
        writer.close();pulse.end();send(reply(0,writer.failure,true)); return 1;
    }
    pulse.end();
    quint64 committed = 0;
    if (!send(reply(0,{},false))) { writer.close("The originating process stopped before logging began."); return 1; }
    QByteArray payload;
    while (receive(payload)) {
        QDataStream s(payload); s.setVersion(QDataStream::Qt_6_0); quint8 kind; s >> kind;
        if (kind == Close) {
            QString reason; s >> reason;
            if (s.status() != QDataStream::Ok || !s.atEnd()) reason = "Invalid log-writer shutdown message.";
            pulse.begin(committed);writer.close(reason);pulse.end();send(reply(committed,writer.failure,true)); return writer.failure.isEmpty() ? 0 : 1;
        }
        quint32 count = 0;
        if (kind == Batch) s >> count;
        if (!count || count > 1024) break;
        std::deque<Event> batch;
        quint64 previous = committed;
        for (quint32 n=0; n<count; ++n) {
            Event e; s >> e;
            if (s.status() != QDataStream::Ok || e.ticket <= previous) break;
            previous = e.ticket; batch.push_back(std::move(e));
        }
        if (batch.size() != count || s.status() != QDataStream::Ok || !s.atEnd()) break;
        pulse.begin(batch.back().ticket);
        if (!writer.apply(batch)) {
            writer.close();pulse.end();send(reply(committed,writer.failure,true)); return 1;
        }
        committed = batch.back().ticket;
        if (writer.stopped) writer.close();
        pulse.end();
        if (!send(reply(committed,writer.failure,writer.stopped))) {
            if (!writer.stopped) writer.close("The originating process stopped before the log was finished.");
            return 1;
        }
        if (writer.stopped) return writer.failure.isEmpty() ? 0 : 1;
    }
    writer.close("The originating process stopped before the log was finished, or sent an invalid message.");
    return 1;
}
