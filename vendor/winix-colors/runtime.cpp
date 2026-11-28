// SPDX-License-Identifier: GPL-2.0-or-later
#include "runtime.h"
#include "experiencecolors.h"
#include <KColorScheme>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QDir>
#include <QEvent>
#include <QDynamicPropertyChangeEvent>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QStyle>
#include <QStandardPaths>
#include <QTimer>
#include <QWidget>

static void initColorResources() { Q_INIT_RESOURCE(experience_colors); }
namespace WinixExplorer::Colors {
QString settingsPath()
{
    if (qEnvironmentVariableIsSet("WINIX_COLOR_CONFIG")) return qEnvironmentVariable("WINIX_COLOR_CONFIG");
    const auto desktop = qEnvironmentVariable("WINIXEXPLORER_DESKTOP_CONFIG_HOME");
    return QDir(desktop.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) : desktop)
        .filePath(QStringLiteral("winixexplorer-appearancerc"));
}
static KSharedConfig::Ptr settings()
{ return KSharedConfig::openConfig(settingsPath(), KConfig::SimpleConfig); }
QString mode()
{
    auto config = settings(); config->reparseConfiguration();
    return KConfigGroup(config, "Appearance").readEntry("Mode", QStringLiteral("Dark")) == QLatin1String("System")
        ? QStringLiteral("System") : QStringLiteral("Dark");
}
class Runtime final : public QObject {
public:
    explicit Runtime(QObject *parent) : QObject(parent)
    {
        initColorResources();
        QFile source(QStringLiteral(":/winixexplorer/colors/dark-tokens.json"));
        if (source.open(QIODevice::ReadOnly)) {
            const auto json = QJsonDocument::fromJson(source.readAll()).object();
            for (auto i = json.begin(); i != json.end(); ++i) tokens.insert(i.key(), QColor(i.value().toString()));
        }
        timer.setSingleShot(true); timer.setInterval(30);
        connect(&timer, &QTimer::timeout, this, [this] { apply(); });
        connect(&watcher, &QFileSystemWatcher::fileChanged, this, [this] { filesChanged = true; timer.start(); });
        connect(&watcher, &QFileSystemWatcher::directoryChanged, this, [this] { filesChanged = true; timer.start(); });
        qApp->installEventFilter(this);
        apply();
    }
    void apply()
    {
        if (applying) return;
        applying = true;
        const bool refreshNativeStyles = filesChanged;
        filesChanged = false;
        const QString selectedMode = mode();
        const bool useDark = selectedMode == QLatin1String("Dark");
        QString path = useDark ? QStringLiteral(":/winixexplorer/colors/CurrentDark.colors") : QString();
        auto config = useDark ? KSharedConfig::openConfig(path, KConfig::SimpleConfig) : KSharedConfig::openConfig(QStringLiteral("kdeglobals"));
        config->reparseConfiguration();
        if (!useDark) {
            KSharedConfig::openConfig()->reparseConfiguration();
            // KDE can store only a scheme name instead of expanded Colors groups.
            if (!config->hasGroup(QStringLiteral("Colors:View"))) {
                const QString name = KConfigGroup(config, "General").readEntry("ColorScheme", QString());
                const QString native = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("color-schemes/%1.colors").arg(name));
                if (!native.isEmpty()) { path = native; config = KSharedConfig::openConfig(path, KConfig::SimpleConfig); config->reparseConfiguration(); }
            }
        }
        const QPalette palette = KColorScheme::createApplicationPalette(config);
        qApp->setProperty("winix.colors.tokens", useDark ? tokens : QVariantMap{});
        QVariantMap semantic;
        const KColorScheme scheme(QPalette::Active, KColorScheme::View, config);
        semantic.insert(QStringLiteral("negative"), scheme.foreground(KColorScheme::NegativeText).color());
        semantic.insert(QStringLiteral("positive"), scheme.foreground(KColorScheme::PositiveText).color());
        semantic.insert(QStringLiteral("neutral"), scheme.foreground(KColorScheme::NeutralText).color());
        qApp->setProperty("winix.colors.semantic", semantic);
        // Header and semantic colors can change without changing any QPalette role.
        const bool changed = refreshNativeStyles || lastMode != selectedMode || lastPalette != palette;
        lastMode = selectedMode; lastPalette = palette;
        qApp->setProperty("winix.colors.mode", lastMode);
        // Breeze refreshes header/menu palettes synchronously on this property.
        // Reparse native KDE readers before notifying it, including same-path System updates.
        const bool pathChanged = qApp->property("KDE_COLOR_SCHEME_PATH").toString() != path;
        qApp->setProperty("KDE_COLOR_SCHEME_PATH", path);
        if (!pathChanged && changed) {
            QDynamicPropertyChangeEvent event(QByteArrayLiteral("KDE_COLOR_SCHEME_PATH"));
            QCoreApplication::sendEvent(qApp, &event);
        }
        qApp->setPalette(palette);
        watch(path);
        if (changed) {
            // A mode change may have identical base palettes. Notify custom paint/QSS consumers too.
            QList<QPointer<QWidget>> widgets;
            for (auto *widget : QApplication::allWidgets()) widgets.append(widget);
            for (const auto &widget : widgets) {
                if (!widget) continue;
                widget->style()->unpolish(widget);
                widget->style()->polish(widget);
                QEvent event(QEvent::PaletteChange);
                QCoreApplication::sendEvent(widget, &event);
                widget->update();
            }
        }
        if (changed) {
            // Native tools-area palettes must be refreshed after QSS repolishing,
            // which can otherwise restore an earlier widget palette.
            QDynamicPropertyChangeEvent event(QByteArrayLiteral("KDE_COLOR_SCHEME_PATH"));
            QCoreApplication::sendEvent(qApp, &event);

        }
        applying = false;
    }
protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (!applying && watched == qApp && event->type() == QEvent::ApplicationPaletteChange) timer.start();
        return false;
    }
private:
    void watch(const QString &schemePath)
    {
        QStringList paths{settingsPath()};
        if (!schemePath.isEmpty() && !schemePath.startsWith(QLatin1Char(':'))) paths << schemePath;
        for (const auto &root : QStandardPaths::standardLocations(QStandardPaths::ConfigLocation)) paths << QDir(root).filePath(QStringLiteral("kdeglobals"));
        for (const auto &file : paths) {
            const auto dir = QFileInfo(file).absolutePath();
            if (QFile::exists(dir) && !watcher.directories().contains(dir)) watcher.addPath(dir);
            if (QFile::exists(file) && !watcher.files().contains(file)) watcher.addPath(file);
        }
    }
    QFileSystemWatcher watcher;
    QTimer timer;
    QVariantMap tokens;
    QString lastMode;
    QPalette lastPalette;
    bool applying = false;
    bool filesChanged = false;
};
static Runtime *runtime = nullptr;
void initialize()
{
    if (!qApp || runtime) return;
    runtime = new Runtime(qApp);
}
void reload() { if (runtime) runtime->apply(); }
bool saveMode(const QString &value, QString *error)
{
    if (value != QLatin1String("Dark") && value != QLatin1String("System")) return false;
    auto config = settings();
    if (!config->isConfigWritable(false)) { if (error) *error = QStringLiteral("Could not save the appearance mode."); return false; }
    KConfigGroup group(config, "Appearance");
    const bool had = group.hasKey("Mode"); const QString old = group.readEntry("Mode", QString());
    group.writeEntry("Mode", value, KConfig::Notify);
    if (!group.sync()) {
        if (had) group.writeEntry("Mode", old); else group.deleteEntry("Mode");
        if (error) *error = QStringLiteral("Could not save the appearance mode.");
        return false;
    }
    reload();
    return true;
}
}
