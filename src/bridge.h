// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QObject>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QVariantMap>
#include <QDBusServiceWatcher>
#include <QSet>
#include <QStringList>

class Bridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(int liveJobs READ liveJobs WRITE setLiveJobs NOTIFY liveJobsChanged)
public:
    explicit Bridge(QObject *parent = nullptr);
    ~Bridge() override;
    bool active() const { return m_active; }
    int liveJobs() const { return m_liveJobs; }
    void setLiveJobs(int count);
    Q_INVOKABLE void publish(const QString &key, const QVariantMap &data);
    Q_INVOKABLE void forget(const QString &key);
Q_SIGNALS:
    void activeChanged();
    void liveJobsChanged();
    void command(const QString &key, const QString &action);
private Q_SLOTS:
    void refresh();
    void configurationChanged();
    void receiveCommand(const QString &token, const QString &action);
private:
    void setActive(bool value);
    void requestActivation();
    void fallBack(const QString &reason);
    QSet<QString> m_presented;
    QStringList m_activationQueue;
    QString m_activationKey;
    quint32 m_activationSerial = 0;
    QString m_prefix;
    QString m_config;
    int m_liveJobs = 0;
    bool m_active = false;
    bool m_probePending = false;
    bool m_registered = false;
    bool m_deliveryFailed = false;
    quint64 m_generation = 0;
    QFileSystemWatcher m_files;
    QDBusServiceWatcher m_service;
    QTimer m_timer;
    QTimer m_retry;
};
