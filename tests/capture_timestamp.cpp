// SPDX-License-Identifier: GPL-3.0-or-later
#include <QApplication>
#include <KDialogJobUiDelegate>
#include <KJob>
#include <KJobWidgets>
#include <KUserTimestamp>
#include <cstdio>

class FixtureJob final : public KJob {
public:
    void start() override {}
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (app.platformName() != QStringLiteral("xcb")) return 2;
    KUserTimestamp::updateUserTimestamp(123456);
    const auto expected = KUserTimestamp::userTimestamp();
    if (!expected) return 3;
    FixtureJob job;
    job.setUiDelegate(new KDialogJobUiDelegate);
    if (KJobWidgets::userTimestamp(&job) != expected) return 4;
    std::printf("PASS native X11 job user timestamp retained: %lu\n", expected);
}
