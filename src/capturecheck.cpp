// SPDX-License-Identifier: GPL-3.0-or-later
#include <QCoreApplication>
#include <QDir>
#include <QLibrary>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().size() != 2) return 2;
    const QDir directory(app.arguments().at(1));
    QLibrary kio(directory.filePath(QStringLiteral("libKF6KIOCore.so.6")));
    QLibrary widgets(directory.filePath(QStringLiteral("libKF6JobWidgets.so.6")));
    kio.setLoadHints(QLibrary::ResolveAllSymbolsHint);
    widgets.setLoadHints(QLibrary::ResolveAllSymbolsHint);
    if (!kio.load()) {
        QTextStream(stderr) << kio.errorString() << '\n';
        return 1;
    }
    if (!widgets.load()) {
        QTextStream(stderr) << widgets.errorString() << '\n';
        return 1;
    }
    return 0;
}
