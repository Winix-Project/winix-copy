// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "logprotocol.h"
#include <QJsonObject>

namespace WinixCopyLog::Recovery {
// The outbox is local and independent of the configured (possibly removable)
// log volume. Tickets belong to this operation and survive delivery retries.
QString root();
QString path(const QString &database);
QString runtime(const QString &outbox);
QString volume(const QString &file);
bool outcome(const Protocol::Event &event);
bool atomic(const QString &file,const QByteArray &data,QString &error,bool durable=true);
bool json(const QString &file,const QJsonObject &value,QString &error,bool durable=true);
QJsonObject readJson(const QString &file);
// Publish the manifest only after acquiring the returned publisher lease.
// The caller owns this descriptor until all batches and the seal are durable.
bool create(const QString &database,const QString &operation,const QString &scope,int &publisher,QString &error);
bool append(const QString &outbox,const std::deque<Protocol::Event> &batch,QString &error);
bool seal(const QString &outbox,quint64 ticket,qint64 results,QString &error);
bool readBatch(const QString &file,std::deque<Protocol::Event> &batch,QString &error);
QStringList batches(const QString &outbox);
QJsonObject status(const QString &database);
void start();
}
