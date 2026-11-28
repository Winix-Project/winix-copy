// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QByteArray>
#include <QDataStream>
#include <QIODevice>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QVariant>
#include <QString>
#include <deque>

namespace WinixCopyLog::Protocol {
inline constexpr quint32 magic = 0x57584c47;
inline constexpr quint32 workingMagic = 0x57584c42;
inline constexpr quint16 version = 1;
inline constexpr int writerSilenceTimeoutMs = 5000;
inline constexpr int writerWorkTimeoutMs = 60000;
inline constexpr auto workingRepliesEnvironment = "WINIXCOPY_LOG_WORKING_REPLIES";
inline constexpr quint32 maxFrame = 32 * 1024 * 1024;
// Keep the original frame and Item encoding readable by new helpers serving
// already-running publishers. New publishers add explicit inventory/plan data.
enum Type { Item, Subtree, Rename, Incomplete, Barrier, Finish, Inventory, BeginAttempt, Plan, Result };
enum Request : quint8 { Batch, Close };
enum ReadRequest : quint8 { Execute, Fetch, Release, Begin, Commit, Rollback };
inline QString executable() {
    const auto configured=qEnvironmentVariable("WINIXCOPY_LOG_WRITER");
    if(!configured.isEmpty())return QDir::isAbsolutePath(configured)?configured:QString();
    const auto sibling=QCoreApplication::applicationDirPath()+"/winix-copy-log-writer";
    return QFileInfo(sibling).isExecutable()?sibling:QStandardPaths::findExecutable("winix-copy-log-writer");
}
struct Event {
    Type type = Item;
    QString source={}, destination={}, kind={}, state={}, detail={}, identity={}, name={};
    qint64 size = -1, time = 0;
    quint64 ticket = 0;
    int code = 0;
};
// Qt_6_0 encodes seven UTF-16 strings with 32-bit byte lengths, followed
// by fixed-width scalars. Count in 64 bits before allocating a frame.
inline qint64 encodedSize(const Event &e) {
    return 57 + 2 * (qint64(e.source.size()) + e.destination.size() + e.kind.size()
        + e.state.size() + e.detail.size() + e.identity.size() + e.name.size());
}
inline QDataStream &operator<<(QDataStream &s, const Event &e) {
    return s << quint8(e.type) << e.source << e.destination << e.kind << e.state
             << e.detail << e.identity << e.name << e.size << e.time << e.ticket << qint32(e.code);
}
inline QDataStream &operator>>(QDataStream &s, Event &e) {
    quint8 type=0; qint32 code=0;
    s >> type >> e.source >> e.destination >> e.kind >> e.state >> e.detail
      >> e.identity >> e.name >> e.size >> e.time >> e.ticket >> code;
    if (type > Result) s.setStatus(QDataStream::ReadCorruptData);
    e.type = Type(type); e.code = code; return s;
}
inline QByteArray frame(const QByteArray &payload) {
    if (payload.isEmpty() || quint64(payload.size()) > maxFrame) return {};
    QByteArray result;
    QDataStream s(&result, QIODevice::WriteOnly); s.setVersion(QDataStream::Qt_6_0);
    s << quint32(payload.size()); result += payload; return result;
}
inline QByteArray batch(const std::deque<Event> &events) {
    if(events.empty()||events.size()>1024)return {};
    qint64 size=5;
    for(const auto &event:events){size+=encodedSize(event);if(size>maxFrame)return {};}
    QByteArray payload; QDataStream s(&payload,QIODevice::WriteOnly); s.setVersion(QDataStream::Qt_6_0);
    s << quint8(Batch) << quint32(events.size());
    for (const auto &event : events) s << event;
    return frame(payload);
}
inline QByteArray close(const QString &reason) {
    QByteArray payload; QDataStream s(&payload,QIODevice::WriteOnly); s.setVersion(QDataStream::Qt_6_0);
    s << quint8(Close) << reason; return frame(payload);
}
inline QByteArray reply(quint64 committed,const QString &error,bool done) {
    QByteArray payload; QDataStream s(&payload,QIODevice::WriteOnly); s.setVersion(QDataStream::Qt_6_0);
    s << magic << version << committed << error << done; return frame(payload);
}
// A liveness pulse is never an acknowledgement or evidence of a commit. Only
// new publishers opt in, so already-running v1 publishers keep their old frames.
inline QByteArray working(quint64 ticket) {
    QByteArray payload; QDataStream s(&payload,QIODevice::WriteOnly); s.setVersion(QDataStream::Qt_6_0);
    s << workingMagic << version << ticket; return frame(payload);
}
}
