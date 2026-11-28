// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "operationlog.h"
#include <QJsonObject>

// Publishers without item events still have an honest operation lifecycle log.
// Its one work record never replaces native file counters or claims per-file success.
class JobLog {
public:
    explicit JobLog(const QString &operation);
    ~JobLog();
    void update(const QJsonObject &snapshot);
    void requestCancel();
    void supersede();
    QString path() const {return m_writer.path();}
    QString error() const {return m_writer.error();}
private:
    void record(const QString &state,const QString &detail,int error=0);
    WinixCopyLog::Writer m_writer;
    QJsonObject m_snapshot;
    QString m_operation;
    bool m_finished=false;
    bool m_cancelRequested=false;
};
