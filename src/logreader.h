// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>
#include <QVariant>
#include <memory>

struct LogReadState;
class LogReadError {
    QString m_text;
public:
    explicit LogReadError(QString text={}) : m_text(std::move(text)) {}
    QString text() const { return m_text; }
    bool isValid() const { return !m_text.isEmpty(); }
};
// SQLite connections/cursors live in a read-only helper, including page reads,
// background column measurements and streamed exports. No SQL mapping is in UI.
class LogReadDatabase {
    std::shared_ptr<LogReadState> d;
    friend class LogReadQuery;
public:
    LogReadDatabase();
    void setDatabaseName(const QString &path);
    void setConnectOptions(const QString &options);
    bool open();
    void close();
    bool isOpen() const;
    bool isValid() const { return bool(d); }
    bool transaction();
    bool commit();
    bool rollback();
    LogReadError lastError() const;
};
class LogReadQuery {
    std::shared_ptr<LogReadState> d;
    QString sql;
    QVariantList bindings;
    QList<QVariantList> rows;
    QString error;
    quint64 cursor=0;
    qsizetype row=-1;
    bool done=true;
public:
    explicit LogReadQuery(const LogReadDatabase &db);
    ~LogReadQuery();
    LogReadQuery(const LogReadQuery &)=delete;
    bool prepare(const QString &query);
    void bindValue(int index,const QVariant &value);
    void addBindValue(const QVariant &value) { bindings.append(value); }
    void setForwardOnly(bool) {}
    bool exec(const QString &query);
    bool exec();
    bool next();
    QVariant value(int column) const;
    void finish();
    LogReadError lastError() const { return LogReadError(error); }
};
