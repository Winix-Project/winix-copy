// SPDX-License-Identifier: GPL-3.0-or-later
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QTimer>
#include <QDebug>
#include <QDBusConnection>
#include <QJsonDocument>
#include <QJsonObject>
class Host : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.winix.CopyTestBridge1")
public:
    QObject *root=nullptr;
public Q_SLOTS:
    QString Inspect() { return root->property("report").toString(); }
    bool ResetJobDelegates() { return QMetaObject::invokeMethod(root, "resetJobDelegates"); }
    bool RejectUpdate() { return QMetaObject::invokeMethod(root, "rejectUpdate"); }
    QString Status() {return QString::fromUtf8(QJsonDocument(QJsonObject{{"active",root->property("active").toBool()},
        {"count",root->property("count").toInt()},{"nativeCount",root->property("nativeCount").toInt()}}).toJson(QJsonDocument::Compact));}
};
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QCoreApplication::setQuitLockEnabled(false);
    if (argc != 2) return 2;
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    auto *object = component.create();
    if (!object) { qCritical() << component.errors(); return 1; }
    object->setParent(&engine);
    Host host;host.root=object;
    QDBusConnection::sessionBus().registerObject("/Host",&host,QDBusConnection::ExportAllSlots);
    QDBusConnection::sessionBus().registerService("org.winix.CopyTestBridge");
    return app.exec();
}
#include "bridge_host.moc"
