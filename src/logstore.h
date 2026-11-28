// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "logaccess.h"
#include "logprotocol.h"
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QCache>
class QSqlError;

namespace WinixCopyLog {
// This class is used only inside the disposable SQL helper. The inventory is
// mutable scheduling state; attempts and immutable results retain its history.
class LogStore {
public:
    ~LogStore();
    bool open(const QString &filename,const QString &operation,const QString &scope,qint64 publisherPid,const QString &operationId = {},qint64 created = 0);
    bool apply(const std::deque<Protocol::Event> &batch);
    bool deliver(const std::deque<Protocol::Event> &batch);
    QJsonObject deliveryStatus();
    void close(const QString &reason = {});
    void suspend();
    QString failure;
    bool stopped = false;
private:
    bool exec(const QString &sql);
    bool run(QSqlQuery &query);
    bool applyEvent(Protocol::Event event);
    void sqlError(const QSqlError &error);
    bool appendResult(const QVariantList &item,qint64 attempt,const Protocol::Event &event,
                      const QString &action,const QString &state,const QString &scope);
    bool applyItem(Protocol::Event event,const QString &snapshot = {},const QString &action = {},
                   const QString &displayState = {},const QString &scope = QStringLiteral("item"));
    bool recordOutcome(QVariantList item,const Protocol::Event &event,const QString &action,
                       const QString &displayState,const QString &scope);
    bool applySubtree(const Protocol::Event &event);
    bool finish(const Protocol::Event &event);
    AccessLock m_access;
    int m_lease = -1;
    QSqlDatabase m_db;
    QSqlQuery m_upsert,m_inventory,m_attempt,m_insertAttempt,m_endAttempt,m_result;
    struct Attempt { qint64 id=0;QString state,action,destination;int error=0;QVariant started; };
    QCache<qint64,Attempt> m_attemptCache{128};
    QString m_operation,m_scope;
    quint64 m_activity = 0;
    int m_errorCode = 0;
    bool m_recordError = false;
};
}
