// SPDX-License-Identifier: GPL-3.0-or-later
// Read the installed Plasma applet's public Qt resources. No private Qt ABI.
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QLibraryInfo>
#include <QPluginLoader>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    if (argc != 2) {
        qCritical("Usage: winix-copy-applet-source NEW_DIRECTORY");
        return 2;
    }
    const QString id = QStringLiteral("org.kde.plasma.notifications");
    const QString plugin = QLibraryInfo::path(QLibraryInfo::PluginsPath)
        + QStringLiteral("/plasma/applets/") + id + QStringLiteral(".so");
    QLibrary library(plugin);
    if (!library.load()) {
        qCritical().noquote() << library.errorString();
        return 1;
    }
    const QString resource = QStringLiteral(":/qt/qml/plasma/applet/org/kde/plasma/notifications/");
    const QString destination = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
    if (QFileInfo::exists(destination) || !QFileInfo::exists(resource + QStringLiteral("main.qml"))) {
        qCritical("Expected a new destination and the native notification applet's QML sources");
        return 1;
    }
    QJsonObject metadata = QPluginLoader(plugin).metaData().value(QStringLiteral("MetaData")).toObject();
    QJsonObject info = metadata.value(QStringLiteral("KPlugin")).toObject();
    if (info.isEmpty()) {
        qCritical("The native notification applet has no metadata");
        return 1;
    }
    info.insert(QStringLiteral("Id"), id);
    metadata.insert(QStringLiteral("KPlugin"), info);
    metadata.insert(QStringLiteral("KPackageStructure"), QStringLiteral("Plasma/Applet"));
    QDirIterator files(resource, QDir::Files, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString source = files.next();
        const QString target = destination + QStringLiteral("/contents/ui/") + source.mid(resource.size());
        if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !QFile::copy(source, target)) {
            qCritical().noquote() << "Cannot extract native resource" << source;
            return 1;
        }
        QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                         | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    }
    QFile file(destination + QStringLiteral("/metadata.json"));
    const QByteArray json = QJsonDocument(metadata).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size()) {
        qCritical("Cannot write native applet metadata");
        return 1;
    }
    QTextStream(stdout) << plugin << Qt::endl;
    return 0;
}
