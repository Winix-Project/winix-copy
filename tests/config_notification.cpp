// SPDX-License-Identifier: GPL-3.0-or-later
#include <QCoreApplication>
#include <QTimer>
#include <KConfigGroup>
#include <KConfigWatcher>
#include <KSharedConfig>
#include <cstdio>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto config = KSharedConfig::openConfig(QStringLiteral("plasmanotifyrc"), KConfig::SimpleConfig);
    const auto watcher = KConfigWatcher::create(config);
    QObject::connect(watcher.data(), &KConfigWatcher::configChanged, &app,
        [&app](const KConfigGroup &group, const QByteArrayList &keys) {
            if (group.name() != QStringLiteral("org.winix.Explorer") || !keys.contains("ShowBadges")) return;
            if (group.readEntry("ShowBadges", true)) { app.exit(3); return; }
            std::puts("PASS native KConfigWatcher received the live badge preference");
            app.quit();
        });
    QTimer::singleShot(5000, &app, [&app] { app.exit(2); });
    std::puts("READY");
    std::fflush(stdout);
    return app.exec();
}
