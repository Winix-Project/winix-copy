// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>
#include <QJsonObject>
#include <memory>
class QUrl;

namespace WinixCopyLog {
QString directory();
QString safeUrl(const QUrl &url);
bool isRecording(const QString &path);

// A bounded producer queue drains to a durable local outbox. Isolated SQL
// helpers replay stable tickets and acknowledge only committed transactions.
class Writer {
public:
    explicit Writer(const QString &operation,const QString &scope=QStringLiteral("items"));
    ~Writer();
    Writer(const Writer &) = delete;
    QString path() const;
    QString error() const;
    bool accepting() const;
    void item(const QString &source, const QString &destination, const QString &kind,
              qint64 size = -1, const QString &state = QStringLiteral("Pending"), const QString &detail = {}, int code = 0,
              const QString &identity = {}, const QString &name = {});
    void plan(const QJsonObject &description);
    void inventory(const QString &source, const QString &destination, const QString &kind,
                   qint64 size, const QString &identity, const QJsonObject &sourceSnapshot = {});
    void begin(const QString &source, const QString &destination, const QString &kind,
               qint64 size, const QString &detail, const QString &identity,
               const QJsonObject &sourceSnapshot = {});
    void result(const QString &source, const QString &destination, const QString &kind,
                const QString &state, const QString &detail, int code, const QString &identity,
                const QString &action = {}, const QString &displayState = {});
    void subtree(const QString &source, const QString &destination, const QString &state, const QString &detail);
    void renameDestination(const QString &oldDestination, const QString &newDestination);
    void incomplete(const QString &reason);
    bool flush();
    bool persist();
    void finish(int errorCode, const QString &reason);
    int peakQueue() const;
private:
    struct Private;
    std::shared_ptr<Private> d;
};
}
