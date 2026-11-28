// SPDX-License-Identifier: LGPL-2.0-or-later
#pragma once
#include "operationlog.h"
#include "copyjob.h"
#include <QObject>
#include <QPointer>
#include <QMap>
#include <QTimer>
#include <functional>

namespace WinixCopyLog {
class Capture : public QObject {
public:
    Capture(KIO::CopyJob *job, KIO::CopyJob::CopyMode mode,bool asMethod=false);
    Capture(KJob *job,const QString &operation,bool recursive=true);
    ~Capture() override;
    static bool enabled();
    class Suppress {public: Suppress(); ~Suppress();};
    void completed(const QUrl &source,const QUrl &destination,bool directory,bool subtree=false);
    QUrl destinationFor(const QUrl &source) const;
    bool prepare(const QList<QUrl> &sources, const QUrl &destination, bool asMethod, std::function<void()> ready,
                 const QJsonObject &options = {});
    bool healthy();
    void discover(const QUrl &source,const QUrl &destination,const QString &kind,qint64 size,const QJsonObject &snapshot = {});
    void start(const QUrl &source,const QUrl &destination,const QString &kind,qint64 size,bool overwrite=false);
    void skipped(const QUrl &source,bool directory,const QString &reason = {});
    void inventoryError(const QUrl &source,const QString &reason);
    void cleanupError(const QUrl &source,const QString &reason,int code);
    void cleanupDone(const QUrl &source);
    void sourceError(const QUrl &source,const QString &reason,int code);
private:
    void next();
    void finish();
    KJob *m_job;
    QString m_operation;
    bool m_recursive=true;
    QMap<QString,QUrl> m_targets;
    std::unique_ptr<Writer> m_writer;
    QPointer<KJob> m_inventory;
    QList<QUrl> m_sources;
    QUrl m_destination,m_current,m_currentDestination;
    int m_index=0;
    bool m_preparing=false,m_prepared=false,m_destinationDirectory=false,m_asMethod=false,m_finished=false,m_reported=false;
    bool m_strict=false;
    std::function<void()> m_ready;
    QTimer m_health;
};
}
