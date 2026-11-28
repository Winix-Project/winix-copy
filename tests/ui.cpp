// SPDX-License-Identifier: GPL-3.0-or-later
#include "window.h"
#include "colors.h"
#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QImage>
#include <QHash>
#include <QHelpEvent>
#include <QToolTip>
#include <QDir>
#include <QLabel>
#include <QLayout>
#include <QProgressBar>
#include <QTest>
#include <QTime>
#include <QTemporaryDir>
#include <QSettings>
#include <QScopeGuard>
#include <QTableView>
#include <QScreen>
#include <QPushButton>
#include <QProcess>
#include <QFile>
#include <QSaveFile>
#include <QScrollBar>
#include <QScrollArea>
#include <QSplitter>
#include <QClipboard>
#include <QHeaderView>
#include <QFontMetricsF>
#include <QWheelEvent>
#include <QJsonObject>
#include "logview.h"
#include "operationlog.h"
#include "logoutbox.h"
#include <cmath>

// Count visible ink, including partially covered antialiased pixels. Palette
// assertions separately check the exact text color; thin glyphs need not have
// several almost-opaque pixels on every font renderer or display scale.
static double inkCoverage(const QImage &image, const QColor &ink) {
    QHash<QRgb,int> colors;
    QRgb background=0;int largest=0;
    for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x){
        const auto rgb=image.pixelColor(x,y).rgb();
        const int count=++colors[rgb];
        if(count>largest){largest=count;background=rgb;}
    }
    const double contrast=qGray(ink.rgb())-qGray(background);
    if(std::abs(contrast)<30)return 0;
    double coverage=0;
    for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x){
        const double amount=(qGray(image.pixelColor(x,y).rgb())-qGray(background))/contrast;
        if(amount>.1)coverage+=qBound(0.0,amount,1.0);
    }
    return coverage;
}

class PaintCounter : public QObject {
public:
    int count=0;
    bool eventFilter(QObject *,QEvent *event) override {
        if(event->type()==QEvent::Paint)++count;
        return false;
    }
};

class LayoutCounter : public QObject {
public:
    QWidget *window=nullptr;
    int layouts=0,paints=0;
    bool eventFilter(QObject *object,QEvent *event) override {
        auto *widget=qobject_cast<QWidget*>(object);
        if(widget&&widget->window()==window){
            if(event->type()==QEvent::LayoutRequest)++layouts;
            if(event->type()==QEvent::Paint)++paints;
        }
        return false;
    }
};

class UiTests : public QObject {
    Q_OBJECT
    QTemporaryDir m_profile;
    void setTestTheme(bool useDark) {
        if(!useDark) {
            QFile source(QStringLiteral("/usr/share/color-schemes/BreezeLight.colors"));QVERIFY(source.open(QIODevice::ReadOnly));
            QSaveFile dest(m_profile.path()+"/kdeglobals");QVERIFY(dest.open(QIODevice::WriteOnly));dest.write(source.readAll());QVERIFY(dest.commit());
        }
        QVERIFY(WinixExplorer::Colors::saveMode(useDark?QStringLiteral("Dark"):QStringLiteral("System")));
        WinixExplorer::Colors::reload();QCoreApplication::processEvents();
    }
    QJsonObject sample(int percent=58) {
        return {{"summary","Copying"},{"application","Winix Explorer"},{"state","running"},{"percentage",percent},
            {"processedBytes",3291686912.0*percent/100.0},{"totalBytes",3291686912.0},{"totalFiles",1},{"processedFiles",1},
            {"speed",180000000.0},{"value1","/home/example/Downloads/HBCD_PE_x64.iso"},
            {"value2","/tmp/Winix Copy test/HBCD_PE_x64.iso"},{"suspendable",true},{"killable",true}};
    }
    bool blue(const QColor &color) {return color.blue()>color.red()+20&&color.blue()>color.green()+10&&color.green()>color.red()+8;}
    bool green(const QColor &color) {return color.green()>color.red()+20&&color.green()>color.blue()+20;}
    bool pauseColor(const QColor &color) {
        if(WinixExplorer::Colors::dark())return color.red()>180&&color.green()>150&&color.blue()<70;
        const auto expected=WinixExplorer::Colors::semantic("neutral",qApp->palette());
        return std::abs(color.red()-expected.red())<30&&std::abs(color.green()-expected.green())<30&&std::abs(color.blue()-expected.blue())<30;
    }
    QString layoutProblem(ProgressWindow &window){
        auto *outer=window.findChild<QScrollArea*>("operationsScrollArea");
        if(!outer||window.cards.isEmpty())return "Missing operations";
        if(outer->widget()->height()<outer->viewport()->height())return "Unowned outer tail";
        if(outer->widget()->width()!=outer->viewport()->width())return "Incorrect scroll gutter";
        QList<JobCard*> ordered=window.cards.values();
        std::sort(ordered.begin(),ordered.end(),[](auto *a,auto *b){return a->y()<b->y();});
        int bottom=0;
        for(auto *card:ordered){
            auto *upper=card->findChild<QWidget*>("operationUpper",Qt::FindDirectChildrenOnly);
            auto *lower=card->findChild<QWidget*>("fileLogPanel",Qt::FindDirectChildrenOnly);
            if(!upper||card->layout()->count()!=(lower?2:1))return "Operation has a third part";
            if(card->y()!=bottom)return "Gap between operations";
            bottom=card->y()+card->height();
            if(upper->minimumHeight()!=upper->maximumHeight())return "Upper part stretches";
            if(card->logsVisible()){
                if(!lower||lower->y()!=upper->geometry().bottom()+1||lower->geometry().bottom()!=card->height()-1)return "Gap below or above log";
                auto *edge=lower->findChild<QWidget*>("logHeightHandle",Qt::FindDirectChildrenOnly);
                if(!edge||edge->geometry().bottom()!=lower->height()-1||edge->palette().color(QPalette::Window)!=lower->palette().color(QPalette::Window))return "Resize edge outside black pane";
                if(lower->height()<160)return "Log below minimum height";
            }else if(upper->geometry().bottom()!=card->height()-1)return "Tail after closed log";
        }
        if(bottom!=outer->widget()->height())return "Unowned content tail";
        return {};
    }
private Q_SLOTS:
    void initTestCase(){qputenv("WINIXCOPY_LOG_RECOVERY_DIRECTORY",(m_profile.path()+"/recovery").toUtf8());qputenv("XDG_CONFIG_HOME",m_profile.path().toUtf8());qputenv("WINIXCOPY_LOG_DIRECTORY",(m_profile.path()+"/logs").toUtf8());
        qputenv("WINIX_COLOR_CONFIG",(m_profile.path()+"/appearance").toUtf8());WinixExplorer::Colors::initialize();
    }
    void init(){setTestTheme(true);QSettings settings(m_profile.path()+"/winixcopyrc",QSettings::IniFormat);settings.remove("Window");settings.remove("Logs");}
    void titleBarPreferences_data(){
        QTest::addColumn<bool>("custom");
        QTest::newRow("windows")<<true;
        QTest::newRow("system")<<false;
    }
    void titleBarPreferences(){
        QFETCH(bool,custom);
        QSettings preferences(m_profile.path()+"/winixcopyrc",QSettings::IniFormat);
        preferences.setValue("Window/WindowsStyleTitleBar",custom);preferences.sync();
        WinixCopyLog::Writer records("Copy");
        records.item("file:///tmp/source","file:///tmp/target","File",128,"Completed");QVERIFY(records.flush());
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        auto data=sample();data["logPath"]=records.path();window.updateJob("titlebar",data);window.reveal(false);
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(200);
        auto *caption=window.findChild<QWidget*>("windowsTitleBar");QVERIFY(caption);
        QCOMPARE(caption->isVisible(),custom);QCOMPARE(window.windowFlags().testFlag(Qt::FramelessWindowHint),custom);
        QVERIFY(!window.findChild<QAbstractButton*>("maximizeButton")->isEnabled());
        if(!custom)QVERIFY(!window.windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
        const auto nativeCheck=[&](const QString &label,bool enabled,bool maximizable){
            const auto script=qEnvironmentVariable("WINIX_TITLEBAR_NATIVE_CHECK");
            if(!script.isEmpty()){
                QTest::qWait(300);
                QCOMPARE(QProcess::execute("/usr/bin/python3",{script,QString::number(QCoreApplication::applicationPid()),
                    (custom?"windows-":"system-")+label,enabled?"1":"0",maximizable?"1":"0"}),0);
            }
        };
        nativeCheck("fixed",custom,false);
        QCOMPARE(window.minimumSize(),window.maximumSize());
        auto *details=window.findChild<QAbstractButton*>("detailsButton");QVERIFY(details);
        const auto expandedHeight=window.cards.value("titlebar")->height();
        details->setChecked(false);
        QTRY_VERIFY(window.cards.value("titlebar")->height()<expandedHeight);
        QTRY_COMPARE(layoutProblem(window),QString());
        const auto compact=window.cards.value("titlebar")->size();
        preferences.setValue("Window/WindowsStyleTitleBar",!custom);preferences.sync();window.refreshWindowPreferences();
        QTRY_COMPARE(layoutProblem(window),QString());
        QCOMPARE(window.cards.value("titlebar")->size(),compact);
        preferences.setValue("Window/WindowsStyleTitleBar",custom);preferences.sync();window.refreshWindowPreferences();
        details->setChecked(true);
        QTRY_COMPARE(window.cards.value("titlebar")->height(),expandedHeight);
        QTRY_COMPARE(layoutProblem(window),QString());
        auto *logs=window.findChild<QPushButton*>("showLogsButton");QVERIFY(logs);logs->setChecked(true);
        QTRY_VERIFY(window.findChild<QAbstractButton*>("maximizeButton")->isEnabled());
        if(!custom)QTRY_VERIFY(window.windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
        QVERIFY(window.minimumHeight()<window.maximumHeight());
        nativeCheck("logs",custom,true);
        const auto normal=window.size();
        window.showMaximized();QTRY_VERIFY(window.isMaximized());QTest::qWait(220);
        for(bool enabled:{!custom,custom}){
            preferences.setValue("Window/WindowsStyleTitleBar",enabled);preferences.sync();window.refreshWindowPreferences();
            QTRY_COMPARE(window.windowFlags().testFlag(Qt::FramelessWindowHint),enabled);
            QTRY_COMPARE(caption->isVisible(),enabled);
            QVERIFY(window.isVisible());QVERIFY(window.isMaximized());
            QCOMPARE(window.cards.size(),1);QVERIFY(window.cards.value("titlebar")->logsVisible());
        }
        window.showNormal();QTRY_VERIFY(!window.isMaximized());QTest::qWait(220);
        QVERIFY(window.width()>=normal.width());
        const auto output=qEnvironmentVariable("WINIX_TITLEBAR_SHOTS");
        if(!output.isEmpty()){QDir().mkpath(output);window.grab().save(output+(custom?"/copy-windows.png":"/copy-system-client.png"));}
        logs->setChecked(false);QTest::qWait(250);
        QVERIFY(!window.findChild<QAbstractButton*>("maximizeButton")->isEnabled());
        if(!custom)QVERIFY(!window.windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
        preferences.setValue("Window/WindowsStyleTitleBar",!custom);preferences.sync();window.refreshWindowPreferences();
        QTRY_COMPARE(caption->isVisible(),!custom);
        QVERIFY(!window.findChild<QAbstractButton*>("maximizeButton")->isEnabled());
        if(custom)QVERIFY(!window.windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
        // KWin ignores maximize-button hints on Wayland for a window whose
        // manual width remains resizable. It still must reject a maximize request.
        nativeCheck("switched-manual",!custom,window.minimumSize()!=window.maximumSize());
        window.showMaximized();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isMaximized(),3000);
        QCOMPARE(window.cards.value("titlebar")->data["percentage"].toInt(),58);
        window.hide();
    }
    void durationRetainsFractionsAndLongHours(){
        JobDuration clock;
        QCOMPARE(clock.milliseconds(9000000000LL),0);
        clock.observe("running",10000000000LL);
        clock.observe("paused",10123456789LL);
        QCOMPARE(clock.milliseconds(99000000000LL),123);
        clock.observe("paused",99000000000LL);
        clock.observe("running",100000000000LL);
        clock.observe("stopped",100876543211LL);
        QCOMPARE(clock.milliseconds(200000000000LL),1000);
        QCOMPARE(clock.text(200000000000LL),QString("00:00:01"));
        clock.observe("running",300000000000LL); // A final result cannot restart the same operation.
        QCOMPARE(clock.milliseconds(400000000000LL),1000);
        JobDuration reports;
        reports.observe("running",0);
        for(qint64 i=1;i<=10000;++i)reports.observe("running",i*100000);
        QCOMPARE(reports.milliseconds(1000000000LL),1000);
        reports.observe("stopped",((27*3600LL+2*60+3)*1000+999)*1000000);
        QCOMPARE(reports.text(0),QString("27:02:03"));
        JobDuration paused;
        paused.observe("paused",0);paused.observe("running",9000000000LL);
        QCOMPARE(paused.milliseconds(9500000000LL),500);
        JobDuration finished;
        finished.observe("stopped",9000000000LL);
        QCOMPARE(finished.milliseconds(99000000000LL),0);
    }
    void durationTracksOperationState_data(){
        QTest::addColumn<int>("error");
        QTest::newRow("success")<<0;QTest::newRow("failure")<<5;QTest::newRow("reporting-ended")<<-1;
    }
    void durationTracksOperationState(){
        QFETCH(int,error);
        QSettings settings(m_profile.path()+"/winixcopyrc",QSettings::IniFormat);settings.setValue("Window/AutoClose",false);settings.sync();
        QStringList commands;ProgressWindow window([&](auto,QString action){commands<<action;},[](bool){});
        window.setIntegrationState(true,true);auto data=sample(0);data["processedBytes"]=0;data["totalBytes"]=0;
        window.updateJob("first",data);QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *card=window.cards["first"];auto *label=card->findChild<QLabel*>("duration");QVERIFY(label);
        const auto elapsed=[&]{return card->presentation()["durationMs"].toInteger();};
        QTest::qWait(1100);QVERIFY(elapsed()>=1100);
        // The display refreshes once per second. Sample both expectations once
        // per attempt so descheduling at a second boundary cannot move the target
        // between QTest's comparison and diagnostic re-evaluation. Require a live
        // nonzero label no more than one display tick behind the monotonic clock.
        QTRY_VERIFY(([&] {
            const qint64 milliseconds=elapsed();
            const QString shown=label->text();
            const auto textAt=[](qint64 value) { return QTime(0,0).addMSecs(int(value)).toString("hh:mm:ss"); };
            return shown!=QStringLiteral("00:00:00")
                && (shown==textAt(milliseconds)||shown==textAt(qMax(qint64(0),milliseconds-1000)));
        }()));
        auto *pause=card->findChild<QAbstractButton*>("pauseButton");pause->click();QCOMPARE(commands.last(),QString("pause"));
        const auto pending=elapsed();QTest::qWait(70);QVERIFY(elapsed()>=pending+60);
        data["state"]="paused";window.updateJob("first",data);const auto paused=elapsed();const auto pausedText=label->text();
        QTest::qWait(1100);window.updateJob("first",data);QCOMPARE(elapsed(),paused);QCOMPARE(label->text(),pausedText);
        pause->click();QCOMPARE(commands.last(),QString("resume"));QTest::qWait(70);QCOMPARE(elapsed(),paused);
        data["state"]="running";window.updateJob("first",data);QTest::qWait(180);QVERIFY(elapsed()>=paused+170);
        card->findChild<QAbstractButton*>("detailsButton")->setChecked(false);
        window.hide();const auto hidden=elapsed();QTest::qWait(180);QVERIFY(elapsed()>=hidden+170);
        data["state"]="paused";window.updateJob("first",data);const auto hiddenPaused=elapsed();QTest::qWait(180);QCOMPARE(elapsed(),hiddenPaused);
        data["state"]="running";window.updateJob("first",data);QTest::qWait(180);QVERIFY(elapsed()>=hiddenPaused+170);
        window.reveal(false);card->findChild<QAbstractButton*>("detailsButton")->setChecked(true);
        window.updateJob("second",sample());QVERIFY(window.cards["second"]->presentation()["durationMs"].toInteger()<100);
        data["state"]="stopped";data["error"]=error;window.updateJob("first",data);
        const auto ended=elapsed();const auto endedText=label->text();QTest::qWait(1100);window.updateJob("first",data);
        QCOMPARE(elapsed(),ended);QCOMPARE(label->text(),endedText);window.expireJob("first");QVERIFY(window.cards.contains("first"));
    }
    void communicationLossRetainsTheSameCardAndItsStatistics(){
        ProgressWindow window([](auto,auto){},[](bool){});
        window.setIntegrationState(true,true);
        auto data=sample(20);data["totalBytes"]=10000000;data["processedBytes"]=2000000;
        window.updateJob("retained",data);QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *card=window.cards.value("retained");auto *graph=dynamic_cast<SpeedGraph*>(card->findChild<QWidget*>("speedGraph"));QVERIFY(graph);
        for(int n=0;n<6;++n){QTest::qWait(220);data["processedBytes"]=2000000+n*200000;data["percentage"]=20+n*2;window.updateJob("retained",data);}
        QVERIFY(graph->historySamples().size()>2);QVERIFY(card->presentation()["durationMs"].toInteger()>1000);
        card->findChild<QAbstractButton*>("detailsButton")->setChecked(false);
        const auto history=graph->historySamples();const auto scale=graph->displayedScale();
        window.suspendPresentation();QVERIFY(!window.isVisible());QVERIFY(card->reportingSuspended());
        const auto duration=card->presentation()["durationMs"].toInteger();
        QTest::qWait(240);QCOMPARE(card->presentation()["durationMs"].toInteger(),duration);
        QCOMPARE(graph->historySamples(),history);QCOMPARE(graph->displayedScale(),scale);
        // An identical first snapshot must resume an existing card too.
        window.updateJob("retained",data);QCOMPARE(window.cards.value("retained"),card);
        QVERIFY(!card->reportingSuspended());QCOMPARE(graph->historySamples(),history);
        window.reveal(false);QTest::qWait(160);QVERIFY(card->presentation()["durationMs"].toInteger()>=duration+140);
        QVERIFY(!card->presentation()["detailsVisible"].toBool());
        data["state"]="paused";window.updateJob("retained",data);
        const auto paused=card->presentation()["durationMs"].toInteger();
        window.suspendPresentation();QTest::qWait(100);window.updateJob("retained",data);window.reveal(false);
        QTest::qWait(120);QCOMPARE(card->presentation()["durationMs"].toInteger(),paused);
        QCOMPARE(window.cards.value("retained"),card);QVERIFY(graph->displayedScale()>=scale);
        QCOMPARE(graph->historySamples().first(),history.first());
    }
    void completedProgressAndRetention_data(){
        QTest::addColumn<bool>("darkTheme");QTest::addColumn<bool>("compact");
        QTest::newRow("light-expanded")<<false<<false;
        QTest::newRow("light-compact")<<false<<true;
        QTest::newRow("dark-expanded")<<true<<false;
        QTest::newRow("dark-compact")<<true<<true;
    }
    void completedProgressAndRetention(){
        QFETCH(bool,darkTheme);QFETCH(bool,compact);
        const auto original=qApp->palette();auto colors=original;
        const auto restore=qScopeGuard([&]{qApp->setPalette(original);});
        colors.setColor(QPalette::Window,darkTheme?QColor("#202020"):QColor("#eeeeee"));qApp->setPalette(colors);setTestTheme(darkTheme);
        QStringList commands;ProgressWindow window([&](QString token,QString action){commands<<token+":"+action;},[](bool){});
        window.setIntegrationState(true,true);QVERIFY(window.autoCloseEnabled());
        QSettings settings(m_profile.path()+"/winixcopyrc",QSettings::IniFormat);settings.setValue("Window/AutoClose",false);settings.sync();
        window.updateJob("first",sample(40));QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *card=window.cards["first"];
        if(compact)card->findChild<QAbstractButton*>("detailsButton")->click();
        auto *ring=dynamic_cast<ProgressRing*>(card->findChild<QWidget*>("progressRing"));auto *graph=dynamic_cast<SpeedGraph*>(card->findChild<QWidget*>("speedGraph"));
        QVERIFY(ring && graph);
        const auto greenPixels=[graph,compact](QWidget *widget){
            const auto pixels=widget->grab().toImage();int count=0;
            // Completion colors belong to the plot. The header has its own
            // test, independent of colored subpixel edges in its speed text.
            const int top=widget==graph&&!compact?qRound(20*pixels.devicePixelRatio()):0;
            for(int y=top;y<pixels.height();++y)for(int x=0;x<pixels.width();++x){const auto color=pixels.pixelColor(x,y);if(color.green()>color.red()+20 && color.green()>color.blue()+20)++count;}
            return count;
        };
        QTest::qWait(220); // A real byte interval seeds the measured speed history.
        auto data=sample(100);window.updateJob("first",data);
        QTRY_COMPARE(card->displayedPercent(),99);QCOMPARE(greenPixels(graph),0);
        data["state"]="paused";window.updateJob("first",data);QCOMPARE(greenPixels(graph),0);
        data["state"]="stopped";data["error"]=5;window.updateJob("first",data);QCOMPARE(greenPixels(graph),0);
        data["error"]=-1;window.updateJob("first",data);QCOMPARE(greenPixels(graph),0);
        data["error"]=0;window.updateJob("first",data);QCOMPARE(card->displayedPercent(),100);
        QCOMPARE(graph->displayedFraction(),1.0);QCOMPARE(ring->displayedFraction(),1.0);
        const auto capture=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");
        if(!capture.isEmpty()){QDir().mkpath(capture);QVERIFY(window.grab().save(capture+QString("/completed-%1-%2.png").arg(darkTheme?"dark":"light",compact?"compact":"expanded")));}
        QVERIFY(greenPixels(graph)>10);if(!compact)QVERIFY(greenPixels(ring)>100);
        window.expireJob("first");QVERIFY(window.cards.contains("first"));QVERIFY(window.isVisible());
        window.updateJob("second",sample());QVERIFY(window.cards.contains("first"));QVERIFY(window.cards.contains("second"));
        QCOMPARE(window.cards["second"]->data["state"].toString(),QString("running"));
        QCOMPARE(card->findChild<QAbstractButton*>("cancelButton")->accessibleName(),QString("Dismiss operation"));
        card->findChild<QAbstractButton*>("cancelButton")->click();QVERIFY(!window.cards.contains("first"));QVERIFY(commands.isEmpty());
        window.updateJob("second",data);window.close();QVERIFY(window.cards.isEmpty());QVERIFY(!window.isVisible());QVERIFY(commands.isEmpty());
    }
    void geometryUsesTheSharedDesktopConfig(){
        QTemporaryDir shared;QVERIFY(shared.isValid());
        const auto previous=qgetenv("WINIXEXPLORER_DESKTOP_CONFIG_HOME");
        const auto restore=qScopeGuard([&]{if(previous.isNull())qunsetenv("WINIXEXPLORER_DESKTOP_CONFIG_HOME");else qputenv("WINIXEXPLORER_DESKTOP_CONFIG_HOME",previous);});
        qputenv("WINIXEXPLORER_DESKTOP_CONFIG_HOME",shared.path().toUtf8());
        const auto other=m_profile.path()+"/winixcopyrc";
        QSettings separate(other,QSettings::IniFormat);separate.setValue("Audit/Marker","preserved");separate.sync();
        QFile before(other);QVERIFY(before.open(QIODevice::ReadOnly));const auto original=before.readAll();before.close();
        {
            ProgressWindow window([](auto,auto){},[](bool){});window.updateJob("geometry",sample());
            window.reveal(false);window.move(80,80);QTest::qWait(20);
        }
        QSettings preferences(shared.filePath("winixcopyrc"),QSettings::IniFormat);
        QVERIFY(preferences.contains("Window/NormalGeometry"));
        QFile after(other);QVERIFY(after.open(QIODevice::ReadOnly));QCOMPARE(after.readAll(),original);
    }
    void automaticCloseRetainsFailuresWhenNewJobsArrive(){
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        for(const int error:{5,-1}){
            auto data=sample();data["state"]="stopped";data["error"]=error;
            const auto token=QString::number(error);window.updateJob(token,data);
            window.expireJob(token);QVERIFY(window.cards.contains(token));
        }
        window.updateJob("new",sample());
        QVERIFY(window.cards.contains("5"));QVERIFY(window.cards.contains("-1"));
    }
    void exportSurvivesPanelDestruction(){
        WinixCopyLog::Writer writer("Copy");
        for(int i=0;i<300;++i)writer.item(QString("file:///source/%1").arg(i),{},"File",1,"Completed");
        QVERIFY(writer.flush());
        QTemporaryDir folder;QVERIFY(folder.isValid());const auto output=folder.filePath("export.log");
        auto *panel=new FileLogPanel;panel->setOperation("closing",writer.path());panel->exportTo(output);delete panel;
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(output),10000);
        QFile text(output);QVERIFY(text.open(QIODevice::ReadOnly));QCOMPARE(text.readAll().count('\n'),300);
        writer.finish(0,{});
    }
    void exportCannotReplaceDatabaseCompanions(){
        WinixCopyLog::Writer writer("Copy");writer.item("file:///source/item","file:///target/item","File",1,"Completed");
        QVERIFY(writer.flush());
        FileLogPanel panel;panel.setOperation("test",writer.path());
        QTemporaryDir aliases;QVERIFY(aliases.isValid());
        const auto alias=aliases.filePath("logs");QVERIFY(QFile::link(QFileInfo(writer.path()).absolutePath(),alias));
        for(const auto &suffix:QStringList{"","-wal","-shm","-journal",".lease",".access"}){
            for(const auto &base:QStringList{writer.path(),alias+"/"+QFileInfo(writer.path()).fileName()}){
                panel.exportTo(base+suffix);
                QCOMPARE(panel.findChild<QLabel*>("logStatus")->text(),QString("Choose a different export path."));
            }
        }
        writer.item("file:///source/next","file:///target/next","File",1,"Completed");QVERIFY(writer.flush());writer.finish(0,{});
    }
    void automaticClosePreservesOpenLogs(){
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        window.updateJob("first",sample());auto *card=window.cards["first"];
        card->findChild<QPushButton*>("showLogsButton")->click();
        auto data=sample(100);data["state"]="stopped";window.updateJob("first",data);
        window.expireJob("first");QVERIFY(window.cards.contains("first"));
        QSettings settings(m_profile.path()+"/winixcopyrc",QSettings::IniFormat);settings.setValue("Window/AutoClose",false);settings.sync();
        card->findChild<QPushButton*>("showLogsButton")->click();QTest::qWait(20);QVERIFY(window.cards.contains("first"));
        settings.setValue("Window/AutoClose",true);settings.sync();window.expireJob("first");QVERIFY(window.cards.isEmpty());QVERIFY(!window.isVisible());
    }
    void unchangedLayoutSettles_data(){
        QTest::addColumn<QString>("mode");
        for(const QString &mode:{"expanded","compact","logs","maximized","hidden","minimized"})
            QTest::newRow(qPrintable(mode))<<mode;
    }
    void unchangedLayoutSettles(){
        QFETCH(QString,mode);
        if(mode=="minimized"&&QGuiApplication::platformName().startsWith("wayland"))
            QSKIP("Wayland minimize/restore requires the compositor activation probe; Qt alone cannot reliably expose it.");
        WinixCopyLog::Writer records("Copy");records.item("file:///source/file","file:///target/file","File",10,"Running");QVERIFY(records.flush());
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        auto data=sample();data["state"]="paused";data["logPath"]=records.path();window.updateJob("first",data);
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(250);auto *card=window.cards["first"];
        if(mode!="expanded"&&mode!="compact")card->findChild<QPushButton*>("showLogsButton")->click();
        if(mode=="compact")card->findChild<QAbstractButton*>("detailsButton")->click();
        if(mode=="maximized")window.toggleMaximize();
        if(mode=="hidden")window.hide();
        if(mode=="minimized")window.showMinimized();
        QTest::qWait(300);
        if(mode=="logs")QCOMPARE(window.logPresentation()["scrollMaximum"].toInt(),0);
        LayoutCounter counter;counter.window=&window;qApp->installEventFilter(&counter);
        const QSize before=window.size();const auto columns=card->logModel()->path();
        for(int i=0;i<10;++i){window.updateJob("first",data);QTest::qWait(25);}
        qApp->removeEventFilter(&counter);
        qInfo("Settled %s: %d layout requests, %d paints",qPrintable(mode),counter.layouts,counter.paints);
        QVERIFY2(counter.layouts<20,"Unchanged operation must not keep scheduling layout passes");
        QCOMPARE(window.size(),before);QCOMPARE(card->logModel()->path(),columns);
        if(mode=="hidden")QCOMPARE(counter.paints,0);
        const auto capture=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");
        if(!capture.isEmpty()&&window.isVisible()){QDir().mkpath(capture);window.grab().save(capture+"/settled-"+mode+".png");}
        if(mode=="hidden"){
            records.item("file:///source/file","file:///target/file","File",10,"Completed");QVERIFY(records.flush());
            QTest::qWait(550);QCOMPARE(card->logModel()->completedCount(),0);
        }
        if(mode=="minimized")window.showNormal();
        window.reveal(false);QVERIFY(QTest::qWaitForWindowExposed(&window));
        records.item("file:///source/file","file:///target/file","File",10,"Completed");QVERIFY(records.flush());
        QTRY_COMPARE(card->logModel()->completedCount(),1);records.finish(0,{});
    }
    void windowCloseCancelsAllActiveOperations(){
        QStringList commands;
        ProgressWindow window([&](QString token,QString action){commands<<token+":"+action;},[](bool){});
        window.setIntegrationState(true,true);
        const QStringList operations{"Copying","Moving","Renaming","Deleting","Trashing","Compressing","Extracting","Restoring"};
        for(int i=0;i<operations.size();++i){auto data=sample();data["summary"]=operations[i];if(i%2)data["state"]="paused";window.updateJob(QString::number(i),data);}
        auto finished=sample();finished["state"]="stopped";window.updateJob("finished",finished);
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *close=window.findChild<QAbstractButton*>("closeButton");
        if(!close)for(auto *button:window.findChildren<QAbstractButton*>())if(button->accessibleName()=="Hide progress window")close=button;
        QVERIFY(close);close->click();
        QStringList expected;for(int i=0;i<operations.size();++i)expected<<QString::number(i)+":cancel";
        QCOMPARE(commands,expected);QVERIFY(window.isVisible());
        for(int i=0;i<operations.size();++i)window.removeJob(QString::number(i));
        QVERIFY(!window.isVisible());QVERIFY(window.cards.isEmpty());
        window.updateJob("unsupported",sample());auto unsupported=sample();unsupported["killable"]=false;window.updateJob("unsupported",unsupported);
        commands.clear();window.close();QVERIFY(commands.isEmpty());QVERIFY(window.isVisible());
        QVERIFY(window.findChild<QLabel*>("integrationStatus")->text().contains("cannot be cancelled"));
        window.removeJob("unsupported");
        window.updateJob("old",sample());window.close();
        const auto before=commands;window.updateJob("new",sample());QCOMPARE(commands,before);
        window.removeJob("old");QVERIFY(window.isVisible());QVERIFY(window.cards.contains("new"));
        QVERIFY(window.findChild<QLabel*>("integrationStatus")->isHidden());window.removeJob("new");
    }
    void errorMessagesFitWithBoundedScrolling_data(){
        QTest::addColumn<QString>("view");for(const QString &view:{"expanded","compact","logs","wide-logs"})QTest::newRow(qPrintable(view))<<view;
    }
    void errorMessagesFitWithBoundedScrolling(){
        QFETCH(QString,view);ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        auto data=sample();window.updateJob("first",data);QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *card=window.cards["first"];auto *logs=card->findChild<QPushButton*>("showLogsButton");auto *details=card->findChild<QAbstractButton*>("detailsButton");
        const bool logsOpen=view.contains("logs");if(logsOpen)QTest::mouseClick(logs,Qt::LeftButton);
        if(view=="wide-logs")window.resize(760,620);if(view=="compact")QTest::mouseClick(details,Qt::LeftButton);QTest::qWait(150);
        const int initialUpper=card->findChild<QWidget*>("operationUpper")->height();auto *scroll=window.findChild<QScrollArea*>("operationsScrollArea");QVERIFY(scroll);
        for(const QString &message:{QString("Progress reporting ended. Check the originating application for the result."),
                QString("<html>Cannot transfer ‘<tt>/home/example/Documents/report.txt</tt>’ because it is too large. The destination filesystem only supports files up to 4GiB</html>"),
                QString("Could not unmount device.\nThe reported error was:\nThe device is busy.\n/home/example/Documents/report.txt\nClose the application using this file and try again."),
                QString("Failure: /home/example/")+QString(180,'a')+"/"+QString(180,'b')+"/report.txt",
                QString("Publisher error: ")+QString("An extended error description that must wrap without losing its original content. ").repeated(35)}){
            data["state"]="stopped";data["error"]=174;data["body"]=message;window.updateJob("first",data);QTest::qWait(120);
            auto *label=card->findChild<QLabel*>("operationError");QVERIFY(label&&label->isVisible());QCOMPARE(label->text(),message);QCOMPARE(label->textFormat(),Qt::PlainText);
            QVERIFY(label->height()>=label->heightForWidth(label->width()));QVERIFY(card->findChild<QWidget*>("operationUpper")->height()>initialUpper);
            QVERIFY(window.screen()->availableGeometry().contains(window.geometry()));QVERIFY(card->rect().contains(QRect(details->mapTo(card,QPoint()),details->size())));
            QCOMPARE(card->logsVisible(),logsOpen);
            if(logsOpen)QCOMPARE(card->logPresentation()["height"].toInt(),220);
            scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());QTest::qWait(20);
            const auto dir=qEnvironmentVariable("WINIXCOPY_ERROR_CAPTURE_DIR");if(!dir.isEmpty()){QDir().mkpath(dir);window.grab().save(dir+"/bounded-"+view+".png");}
        }
        data["error"]=0;data["body"]="";window.updateJob("first",data);QTest::qWait(80);const QSize chosen=window.size();if(logsOpen)QTest::mouseClick(logs,Qt::LeftButton);
        Q_UNUSED(chosen);QTRY_COMPARE(window.height(),view=="compact"?168:366);
    }
    void unifiedItemCounts(){
        WinixCopyLog::Writer records("Copy");
        records.item("file:///source/folder","file:///target/folder","Directory",0,"Completed");
        records.item("file:///source/file","file:///target/file","File",10,"Pending");
        records.item("file:///source/link","file:///target/link","Symbolic link",0,"Running");
        records.item("file:///source/skip","file:///target/skip","File",1,"Skipped");
        records.item("file:///source/fail","file:///target/fail","File",1,"Failed");
        QVERIFY(records.flush());
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        auto data=sample();data["totalFiles"]=4;data["processedFiles"]=3;data["logPath"]=records.path();window.updateJob("first",data);
        auto *card=window.cards["first"];
        auto *progress=card->findChild<QLabel*>("itemProgress");
        auto *model=card->logModel();QVERIFY(model);QVERIFY(!card->findChild<QWidget*>("fileLogPanel"));
        QCOMPARE(progress->text(),QString("1 of 5 items completed"));
        QVERIFY(card->findChild<QLabel*>("operationDescription")->text().startsWith("Copying 5 items"));
        QVERIFY(model->status().contains("5 items (1 completed)"));
        QVERIFY(!window.logPresentation()["visible"].toBool());
        // Commit real completions without publishing another native progress
        // update. The hidden panel and card must advance together.
        records.item("file:///source/link","file:///target/link","Symbolic link",0,"Completed");
        records.item("file:///source/file","file:///target/file","File",10,"Completed");
        QVERIFY(records.flush());
        QTRY_COMPARE(progress->text(),QString("3 of 5 items completed"));
        QCOMPARE(model->completedCount(),3);QVERIFY(model->status().contains("5 items (3 completed)"));
        WinixCopyLog::Writer other("Move");other.item("file:///other","file:///elsewhere","Directory",0,"Completed");QVERIFY(other.flush());
        auto second=sample();second["logPath"]=other.path();window.updateJob("second",second);
        auto *secondModel=window.cards["second"]->logModel();QVERIFY(secondModel!=model);
        records.item("file:///source/new","file:///target/new","Directory",0,"Completed");QVERIFY(records.flush());
        QTRY_COMPARE(progress->text(),QString("4 of 6 items completed"));
        QCOMPARE(secondModel->itemCount(),1);QCOMPARE(secondModel->completedCount(),1);
        window.removeJob("second");QCOMPARE(model,card->logModel());QCOMPARE(model->itemCount(),6);
        records.incomplete("Unreadable source directory");QVERIFY(records.flush());
        QTRY_COMPARE(progress->text(),QString("4 of 6 items completed (known)"));
        QVERIFY(model->status().contains("source inventory incomplete"));
        // A late binding replaces the native file counter, and a new job
        // never borrows the previous operation's inventory.
        window.updateJob("unbound",sample());QVERIFY(window.cards["unbound"]->logModel()->path().isEmpty());
        QCOMPARE(window.cards["unbound"]->findChild<QLabel*>("itemProgress")->text(),QString("1 of 1 files"));
        window.updateJob("unbound",data);QCOMPARE(window.cards["unbound"]->logModel()->itemCount(),6);QCOMPARE(model->itemCount(),6);
        records.finish(1,"Cancelled");other.finish(0,{});
    }
    void logDeliveryCountAndRecoveredWarning(){
        WinixCopyLog::Writer records("Copy");records.item("file:///fixture/one","file:///target/one","File",1,"Completed");QVERIFY(records.flush());
        FileLogModel model;QVERIFY(model.open(records.path()));
        FileLogPanel panel;panel.setOperation("recovery-count",records.path(),{},&model);panel.resize(1000,300);panel.show();
        const auto folder=WinixCopyLog::Recovery::runtime(WinixCopyLog::Recovery::path(records.path()));
        auto saved=WinixCopyLog::Recovery::readJson(folder+"/delivery.json");QString error;
        auto fault=saved;fault["error"]="Simulated temporary storage failure";
        QVERIFY(WinixCopyLog::Recovery::json(folder+"/delivery.json",fault,error,false));
        QVERIFY(WinixCopyLog::Recovery::json(folder+"/published.json",{{"results","56"},{"ticket","57"}},error,false));
        auto *label=panel.findChild<QLabel*>("logStatus");QVERIFY(label);
        QTRY_VERIFY(label->isVisible()&&label->text().contains("55 results awaiting confirmed log storage"));
        panel.failure(records.path(),"Earlier D-Bus failure");
        QVERIFY(WinixCopyLog::Recovery::json(folder+"/published.json",{{"results","1"},{"ticket","2"}},error,false));
        QVERIFY(WinixCopyLog::Recovery::json(folder+"/delivery.json",saved,error,false));
        // This panel uses an external model: its status must recover even if
        // the database revision did not change and emits no snapshot signal.
        QTRY_VERIFY(!label->isVisible());records.finish(0,{});
    }
    void logsAndResizableWindow(){
        WinixCopyLog::Writer records("Copy");
        records.item("file:///home/example/report.pdf","file:///media/Backup/report.pdf","File",286720,"Completed");
        records.item("file:///home/example/photo.jpg","file:///media/Backup/photo.jpg","File",1280000,"Completed");
        records.item("file:///home/example/archive.zip","file:///media/Backup/archive.zip","File",7200000,"Failed","Permission denied",13);
        records.item("file:///home/example/video.mp4","file:///media/Backup/video.mp4","File",198000000,"Running");
        QVERIFY(records.flush());
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        auto data=sample();data["logPath"]=records.path();window.updateJob("first",data);window.reveal(false);
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(300);
        auto *button=window.findChild<QPushButton*>("showLogsButton");QVERIFY(button);QTest::mouseClick(button,Qt::LeftButton);
        auto *text=dynamic_cast<LogTextView*>(window.findChild<QAbstractScrollArea*>("fileLogText"));QVERIFY(text&&text->isVisible());
        auto *panel=dynamic_cast<FileLogPanel*>(window.findChild<QWidget*>("fileLogPanel"));QVERIFY(panel);
        QTRY_COMPARE(panel->model()->rowCount(),3);QVERIFY(panel->model()->textLine(0).contains("[COPY FAILED]"));
        QCOMPARE(text->palette().color(QPalette::Window),QColor("#141414"));
        QVERIFY(!window.findChild<QTableView*>());QVERIFY(!window.findChild<QWidget*>("logSelector"));
        QTest::qWait(300);const QSize expanded=QSize(650,700).boundedTo(window.screen()->availableGeometry().adjusted(8,8,-8,-8).size());
        window.resize(expanded);QTRY_COMPARE(window.size(),expanded);window.updateJob("first",data);QCOMPARE(window.size(),expanded);
        auto *maximize=window.findChild<QAbstractButton*>("maximizeButton");QVERIFY(maximize);
        QTest::mouseClick(maximize,Qt::LeftButton);QTRY_VERIFY(window.isMaximized());QTest::qWait(300);
        window.reveal();QVERIFY(window.isMaximized());
        QTest::mouseClick(maximize,Qt::LeftButton);QTRY_VERIFY(!window.isMaximized());QTRY_COMPARE(window.size(),expanded);QTest::qWait(300);
        // Resize by a border mouse drag (the offscreen backend exercises the fallback).
        if(QGuiApplication::platformName()=="offscreen"){
            const QPoint edge(window.width()-2,window.height()/2);QTest::mouseMove(&window,edge);
            // Qt delivers hover to the child under the pointer, which owns
            // the visible border cursor even when the window cursor is unset.
            auto *hovered=QApplication::widgetAt(window.mapToGlobal(edge));QVERIFY(hovered);QVERIFY(hovered->window()==&window);QCOMPARE(hovered->cursor().shape(),Qt::SizeHorCursor);
            QTest::mousePress(&window,Qt::LeftButton,Qt::NoModifier,edge);QTest::mouseMove(&window,edge+QPoint(90,0));QTest::mouseRelease(&window,Qt::LeftButton,Qt::NoModifier,edge+QPoint(90,0));QVERIFY(window.width()>expanded.width()+50);
        }
        const QString folder=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");if(!folder.isEmpty()){QDir().mkpath(folder);window.grab().save(folder+"/terminal-log.png");}
        const QString output=m_profile.path()+"/export.log";panel->exportTo(output);QTRY_VERIFY(QFileInfo::exists(output));
        QFile file(output);QVERIFY(file.open(QIODevice::ReadOnly));const auto content=file.readAll();QCOMPARE(content.count('\n'),3);QVERIFY(content.contains("Permission denied"));
        window.updateJob("second",sample());QCOMPARE(panel->model()->rowCount(),3);QCOMPARE(panel->model()->path(),records.path());
        auto *newCard=window.cards["second"];QTest::mouseClick(newCard->findChild<QPushButton*>("showLogsButton"),Qt::LeftButton);
        auto *newPanel=dynamic_cast<FileLogPanel*>(newCard->findChild<QWidget*>("fileLogPanel"));QVERIFY(newPanel);QCOMPARE(newPanel->model()->rowCount(),0);
        WinixCopyLog::Writer second("Copy");second.item("file:///new-only.txt","file:///new-dest.txt","File",1,"Completed");QVERIFY(second.flush());
        auto newData=sample();newData["logPath"]=second.path();window.updateJob("second",newData);
        QTRY_COMPARE(newPanel->model()->rowCount(),1);QVERIFY(newPanel->model()->textLine(0).contains("new-only.txt"));
        data["percentage"]=60;window.updateJob("first",data);QCOMPARE(panel->model()->path(),records.path());QCOMPARE(newPanel->model()->path(),second.path());
        window.removeJob("first");window.removeJob("second");QVERIFY(!window.isVisible());
        window.close();QProcess reader;reader.start("kreadconfig6",{"--file",m_profile.path()+"/winixcopyrc","--group","Integration","--key","Enabled"});QVERIFY(reader.waitForFinished(5000));QVERIFY(!reader.readAllStandardError().contains("Invalid"));
        records.finish(1,"Cancelled");second.finish(0,{});
    }
    void logSelectionAndReadingStayWithResults(){
        WinixCopyLog::Writer records("Copy");
        for(int i=0;i<40;++i)records.item(QString("file:///source/%1.txt").arg(i),QString("file:///target/%1.txt").arg(i),"File",1,"Completed");
        QVERIFY(records.flush());FileLogModel model;QVERIFY(model.open(records.path()));
        LogTextView view(&model);view.resize(900,180);view.show();QVERIFY(QTest::qWaitForWindowExposed(&view));
        const int height=view.fontMetrics().height()+4;view.verticalScrollBar()->setValue(4*height);
        QTest::mouseClick(view.viewport(),Qt::LeftButton,Qt::NoModifier,QPoint(30,5));view.copySelection();
        const QString selected=QApplication::clipboard()->text();QVERIFY(selected.contains("35.txt"));
        for(int i=40;i<50;++i)records.item(QString("file:///source/%1.txt").arg(i),QString("file:///target/%1.txt").arg(i),"File",1,"Completed");
        QVERIFY(records.flush());QVERIFY(model.refresh());view.copySelection();
        QCOMPARE(QApplication::clipboard()->text(),selected);QCOMPARE(view.verticalScrollBar()->value(),14*height);
        records.finish(0,{});
    }
    void singleLineLogFields(){
        WinixCopyLog::Writer records("Copy");
        const QString name=QString(95,'x')+QString::fromUtf8("_اسم_طويل.txt"),from="/home/example/"+QString(120,'s')+"/"+name,to="/media/Backup/"+QString(170,'d')+"/"+name;
        records.item(QUrl::fromLocalFile(from).toString(),QUrl::fromLocalFile(to).toString(),"File",12,"Paused");records.item("file:///short/second.txt","file:///target/second.txt","File",3,"Completed");
        for(int i=3;i<=25;++i)records.item(QString("file:///pending/%1").arg(i),{},"File",1);
        records.item(QUrl::fromLocalFile(from).toString(),QUrl::fromLocalFile(to).toString(),"File",12,"Completed");QVERIFY(records.flush());
        FileLogPanel panel;panel.setOperation("single-line",records.path());panel.resize(1800,450);panel.show();QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto *view=dynamic_cast<LogTextView*>(panel.findChild<QAbstractScrollArea*>("fileLogText"));QVERIFY(view);auto *header=view->findChild<QHeaderView*>("fileLogHeader");QVERIFY(header);
        const int fixedWidth=int(std::ceil(40*QFontMetricsF(view->font()).horizontalAdvance('M')))+16;QCOMPARE(header->sectionSize(3),fixedWidth);
        QCOMPARE(header->sectionSize(4),fixedWidth);QCOMPARE(header->sectionSize(5),fixedWidth);QCOMPARE(panel.model()->rowCount(),2);
        const auto fields=panel.model()->textFields(0);QCOMPARE(fields[0],QString("#0002"));QCOMPARE(fields[3],name);QCOMPARE(fields[4],QFileInfo(from).path()+"/");
        const int height=view->fontMetrics().height()+4;QTest::mouseClick(view->viewport(),Qt::LeftButton,Qt::NoModifier,QPoint(30,5));view->copySelection();
        const auto copied=QApplication::clipboard()->text();QVERIFY(copied.startsWith("#0002"));QVERIFY(copied.contains(name));QCOMPARE(copied.count('\n'),1);
        QTest::mouseClick(view->viewport(),Qt::LeftButton,Qt::NoModifier,QPoint(30,height+5));view->copySelection();QVERIFY(QApplication::clipboard()->text().contains("second.txt"));
        const QPoint cell(header->x()+header->sectionViewportPosition(3)+10,5);QHelpEvent help(QEvent::ToolTip,cell,view->viewport()->mapToGlobal(cell));QApplication::sendEvent(view->viewport(),&help);QVERIFY(QToolTip::text().contains(name));QToolTip::hideText();
        header->resizeSection(3,160);QCOMPARE(header->sectionSize(3),160);QTest::qWait(30);
        const QString folder=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");if(!folder.isEmpty()){QDir().mkpath(folder);panel.grab().save(folder+"/single-line-fields.png");}
        records.finish(1,"Test fixture ended");
    }
    void logColumnsKeepFixedDefaults_data(){
        QTest::addColumn<bool>("dark");QTest::newRow("dark")<<true;QTest::newRow("light")<<false;
    }
    void logColumnsKeepFixedDefaults(){
        QFETCH(bool,dark);const auto original=qApp->palette();auto colors=original;
        colors.setColor(QPalette::Window,dark?QColor("#202020"):QColor("#eeeeee"));qApp->setPalette(colors);setTestTheme(dark);
        WinixCopyLog::Writer records("Copy");const QList<int> lengths{20,30,5,90,40,65};QStringList from,to;
        for(int i=0;i<lengths.size();++i){
            const QString name(lengths[i],QChar('a'+i));from<<QUrl::fromLocalFile("/"+QString(lengths[i],'s')+"/"+name).toString();to<<QUrl::fromLocalFile("/"+QString(lengths[i],'d')+"/"+name).toString();
            records.item(from[i],to[i],"File",1,"Pending");
        }
        QVERIFY(records.flush());FileLogPanel panel;panel.setOperation("fixed-width",records.path());panel.resize(1800,200);panel.show();QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto *view=dynamic_cast<LogTextView*>(panel.findChild<QAbstractScrollArea*>("fileLogText"));QVERIFY(view);auto *header=view->findChild<QHeaderView*>("fileLogHeader");QVERIFY(header);
        const QFontMetricsF metrics(view->font());const auto width=[&](int chars){return int(std::ceil(metrics.horizontalAdvance('M')*chars))+16;};
        QVector<int> initial;for(int c=0;c<8;++c)initial<<header->sectionSize(c);
        QCOMPARE(initial[2],width(16));for(int c:{3,4,5})QCOMPARE(initial[c],width(40));
        QCOMPARE(initial[0],width(5));QCOMPARE(initial[1],int(std::ceil(metrics.horizontalAdvance("00-00-0000 00:00:00")))+16);QCOMPARE(initial[6],width(14));QCOMPARE(initial[7],width(40));
        QCOMPARE(panel.model()->rowCount(),0);QCOMPARE(panel.model()->itemCount(),6);
        for(int i=0;i<lengths.size();++i){
            records.item(from[i],to[i],"File",1,i==3?"Paused":"Completed");QVERIFY(records.flush());QVERIFY(panel.model()->refresh());QCOMPARE(panel.model()->rowCount(),i+1-(i>=3?1:0));
            for(int c=0;c<8;++c)QCOMPARE(header->sectionSize(c),initial[c]);
        }
        const QString renamed="file:///"+QString(100,'r');records.renameDestination(to[0],renamed);QVERIFY(records.flush());QVERIFY(panel.model()->refresh());
        records.finish(1,"Test fixture ended");QVERIFY(panel.model()->refresh());
        for(int c=0;c<8;++c)QCOMPARE(header->sectionSize(c),initial[c]);
        view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());view->hide();view->show();
        for(int c=0;c<8;++c)QCOMPARE(header->sectionSize(c),initial[c]);
        // All four columns retain manual sizes and reset to the fixed defaults.
        for(int c:{2,3,4,5})header->resizeSection(c,initial[c]+80);
        FileLogModel other;QVERIFY(other.open(records.path()));view->setModel(&other);
        for(int c=0;c<8;++c)QCOMPARE(header->sectionSize(c),initial[c]);
        view->setModel(panel.model());
        for(int c:{2,3,4,5}){QCOMPARE(header->sectionSize(c),initial[c]+80);QVERIFY(QMetaObject::invokeMethod(header,"sectionHandleDoubleClicked",Qt::DirectConnection,Q_ARG(int,c)));QTRY_COMPARE(header->sectionSize(c),initial[c]);}
        const auto folder=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");if(!folder.isEmpty()){QDir().mkpath(folder);panel.grab().save(folder+QString("/fixed-%1.png").arg(dark?"dark":"light"));}
        qApp->setPalette(original);
    }
    void logHeaderEditsAreTemporaryAndManualWidthsWin(){
        WinixCopyLog::Writer first("Extracting","operation");first.item({}, {},"Operation",1,"Running",{},0,"operation","Short");QVERIFY(first.flush());FileLogModel one;QVERIFY(one.open(first.path()));
        WinixCopyLog::Writer second("Delete");second.item("file:///a/x",{},"File",1,"Completed");second.finish(0,{});FileLogModel two;QVERIFY(two.open(second.path()));
        LogTextView view(&one);view.resize(1600,400);view.show();QVERIFY(QTest::qWaitForWindowExposed(&view));auto *header=view.findChild<QHeaderView*>("fileLogHeader");QVERIFY(header);QTest::qWait(80);
        const int width=160;header->resizeSection(3,width);header->moveSection(header->visualIndex(4),0);QCOMPARE(header->visualIndex(4),0);
        first.item({}, {},"Operation",1,"Running",{},0,"operation",QString(90,'W'));QVERIFY(first.flush());QVERIFY(one.refresh());QTest::qWait(80);QCOMPARE(header->sectionSize(3),width);
        view.hide();view.show();QTest::qWait(30);QCOMPARE(header->sectionSize(3),width);QCOMPARE(header->visualIndex(4),0);
        view.setModel(&two);QCOMPARE(header->sectionSize(3),int(std::ceil(40*QFontMetricsF(view.font()).horizontalAdvance('M')))+16);QCOMPARE(header->visualIndex(0),0);view.setModel(&one);QCOMPARE(header->sectionSize(3),width);QCOMPARE(header->visualIndex(4),0);
        FileLogModel reopened;QVERIFY(reopened.open(first.path()));view.setModel(&reopened);QTRY_VERIFY(header->sectionSize(3)>width);QCOMPARE(header->visualIndex(0),0);first.finish(0,{});
    }
    void logHeaderNativeDraggingAndSeparators(){
        WinixCopyLog::Writer records("Copy");const QString name=QString(40,'n')+".txt";records.item("file:///source/"+name,"file:///destination/"+name,"File",1,"Completed");QVERIFY(records.flush());
        FileLogModel model;QVERIFY(model.open(records.path()));QWidget host;host.resize(1800,400);LogTextView view(&model,&host);view.setGeometry(host.rect());host.show();QVERIFY(QTest::qWaitForWindowExposed(&host));auto *header=view.findChild<QHeaderView*>("fileLogHeader");QVERIFY(header);
        const int defaultWidth=int(std::ceil(40*QFontMetricsF(view.font()).horizontalAdvance('M')))+16;QCOMPARE(header->sectionSize(3),defaultWidth);
        QVERIFY(header->sectionsMovable()&&header->isFirstSectionMovable());QCOMPARE(header->sectionResizeMode(3),QHeaderView::Interactive);
        const int middle=header->height()/2;const QPoint grip(header->sectionViewportPosition(3)+header->sectionSize(3)-1,middle);
        QTest::mousePress(header->viewport(),Qt::LeftButton,Qt::NoModifier,grip);QTest::mouseMove(header->viewport(),grip+QPoint(170,0),30);QTest::mouseRelease(header->viewport(),Qt::LeftButton,Qt::NoModifier,grip+QPoint(170,0));QTRY_VERIFY(header->sectionSize(3)>defaultWidth+100);
        header->resizeSection(3,1);QCOMPARE(header->sectionSize(3),int(std::ceil(QFontMetricsF(view.font()).horizontalAdvance("Name")))+16);header->resizeSection(3,defaultWidth+170);
        const QPoint start(header->sectionViewportPosition(3)+30,middle),finish(4,middle);QTest::mousePress(header->viewport(),Qt::LeftButton,Qt::NoModifier,start);
        for(int step=1;step<=10;++step)QTest::mouseMove(header->viewport(),start+(finish-start)*step/10,12);
        QTest::mouseRelease(header->viewport(),Qt::LeftButton,Qt::NoModifier,finish);QTRY_COMPARE(header->visualIndex(3),0);QVERIFY(header->visualIndex(0)>0);
        const auto checkDividers=[&]{
            const auto image=header->viewport()->grab().toImage();const qreal scale=image.devicePixelRatio();
            const QColor ink=header->palette().color(QPalette::WindowText);
            for(int logical=0;logical<header->count();++logical){
                const int x=qRound(header->sectionViewportPosition(logical)*scale);if(x<0||x+2>=image.width())continue;
                int pixels=0;for(int delta=-2;delta<=2;++delta)if(x+delta>=0&&image.pixelColor(x+delta,qRound(middle*scale))==ink)++pixels;
                QCOMPARE(pixels,header->visualIndex(logical)>0?1:0);
            }
        };
        QTest::qWait(30);checkDividers();
        const QString folder=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");if(!folder.isEmpty()){QDir().mkpath(folder);view.grab().save(folder+"/header-reordered.png");}
        const QPoint handle(header->sectionViewportPosition(3)+header->sectionSize(3)-1,middle);QTest::mouseDClick(header->viewport(),Qt::LeftButton,Qt::NoModifier,handle);QTRY_COMPARE(header->sectionSize(3),defaultWidth);
        const auto original=qApp->palette();auto light=original;light.setColor(QPalette::Window,Qt::white);light.setColor(QPalette::WindowText,Qt::black);light.setColor(QPalette::Text,Qt::black);qApp->setPalette(light);setTestTheme(false);QTest::qWait(30);checkDividers();
        if(!folder.isEmpty())view.grab().save(folder+"/header-light.png");
        for(int offset:{1,2,3,7}){header->setOffset(offset);QTest::qWait(10);checkDividers();}header->setOffset(0);
        qApp->setPalette(original);setTestTheme(true);QTest::qWait(30);checkDividers();
        if(!folder.isEmpty()){QTest::qWait(30);view.grab().save(folder+"/header-auto-restored.png");}records.finish(0,{});
    }
    void largeLogUsesFixedWidths(){
        WinixCopyLog::Writer records("Copy");const int total=50000;for(int i=0;i<total;++i){const QString name=QString("report-%1.txt").arg(i,6,10,QChar('0'));records.item("file:///bench/source/"+name,"file:///bench/destination/"+name,"File",1,"Completed");}QVERIFY(records.flush());records.finish(0,{});
        FileLogModel model;QVERIFY(model.open(records.path()));LogTextView view(&model);auto *header=view.findChild<QHeaderView*>("fileLogHeader");QVERIFY(header);
        QCOMPARE(model.rowCount(),total);
        const auto width=[&](int chars){return int(std::ceil(QFontMetricsF(view.font()).horizontalAdvance('M')*chars))+16;};
        // Defaults are ready before showing the view or fetching any row page.
        QCOMPARE(model.cachedRows(),0);QCOMPARE(header->sectionSize(0),width(6));QCOMPARE(header->sectionSize(2),width(16));for(int c:{3,4,5})QCOMPARE(header->sectionSize(c),width(40));
        view.resize(1200,400);view.show();QVERIFY(QTest::qWaitForWindowExposed(&view));QVERIFY(model.cachedRows()<=128);
        view.verticalScrollBar()->setValue(view.verticalScrollBar()->maximum());QTest::qWait(30);QVERIFY(model.cachedRows()<=512);QCOMPARE(header->sectionSize(2),width(16));for(int c:{3,4,5})QCOMPARE(header->sectionSize(c),width(40));
    }
    void singleLineLogRefreshPreservesReadingPosition(){
        WinixCopyLog::Writer records("Copy");for(int i=0;i<100;++i)records.item(QString("file:///source/%1/%2.txt").arg(QString(100,'s')).arg(i),QString("file:///target/%1/%2.txt").arg(QString(100,'d')).arg(i),"File",1,"Completed");QVERIFY(records.flush());
        FileLogPanel panel;panel.setOperation("scroll",records.path());panel.resize(1200,400);panel.show();QVERIFY(QTest::qWaitForWindowExposed(&panel));QTest::qWait(60);auto *view=dynamic_cast<LogTextView*>(panel.findChild<QAbstractScrollArea*>("fileLogText"));QVERIFY(view);
        view->verticalScrollBar()->setValue(350);QTest::qWait(40);QTest::mouseClick(view->viewport(),Qt::LeftButton,Qt::NoModifier,QPoint(30,10));view->copySelection();const auto before=QApplication::clipboard()->text();QVERIFY(!before.isEmpty());
        records.incomplete("Unreadable directory fixture");QVERIFY(records.flush());QVERIFY(panel.model()->refresh());QTest::qWait(60);QTest::mouseClick(view->viewport(),Qt::LeftButton,Qt::NoModifier,QPoint(30,10));view->copySelection();QCOMPARE(QApplication::clipboard()->text(),before);records.finish(1,"Test fixture ended");
    }
    void legacyScreenSizedWindowRestores(){
        const auto available=QGuiApplication::primaryScreen()->availableGeometry();
        QSettings s(m_profile.path()+"/winixcopyrc",QSettings::IniFormat);s.setValue("Window/Size",available.size());s.setValue("Window/LogsVisible",true);s.sync();
        ProgressWindow window([](auto,auto){},[](bool){});window.reveal(false);QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(300);
        QVERIFY(window.width()<available.width());QVERIFY(window.height()<available.height());
        QVERIFY(available.contains(window.geometry()));
        window.updateJob("first",sample());QTest::mouseClick(window.findChild<QPushButton*>("showLogsButton"),Qt::LeftButton);
        window.toggleMaximize();QTRY_VERIFY(window.isMaximized());QTest::qWait(300);window.toggleMaximize();QTRY_VERIFY(!window.isMaximized());QTest::qWait(300);
        QVERIFY(window.width()<available.width());QVERIFY(window.height()<available.height());
    }
    void closingLogsFitsUpperPart_data(){
        QTest::addColumn<QString>("previousState");for(const QString &state:{"resized","maximized","restoring","collapse-maximized"})QTest::newRow(qPrintable(state))<<state;
    }
    void closingLogsFitsUpperPart(){
        QFETCH(QString,previousState);ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);window.updateJob("first",sample());QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(200);
        auto *card=window.cards["first"];auto *logs=card->findChild<QPushButton*>("showLogsButton");auto *details=card->findChild<QAbstractButton*>("detailsButton");
        logs->setChecked(true);QTest::qWait(60);window.resize(700,620);QTest::qWait(150);
        if(previousState!="resized"){window.toggleMaximize();QTRY_VERIFY(window.isMaximized());QTest::qWait(250);if(previousState=="restoring"){window.toggleMaximize();QTRY_VERIFY(!window.isMaximized());QTest::qWait(250);}}
        const bool collapsed=previousState=="collapse-maximized";if(collapsed)details->setChecked(false);
        logs->setChecked(false);QTRY_VERIFY(!window.isMaximized());QTRY_COMPARE(window.height(),collapsed?168:366);QTRY_COMPARE(window.width(),700);
        auto *scroll=window.findChild<QScrollArea*>("operationsScrollArea");QCOMPARE(scroll->widget()->height(),scroll->viewport()->height());QVERIFY(!logs->isChecked());
        window.resize(window.width(),window.screen()->availableGeometry().height()-16);QTest::qWait(80);QCOMPARE(window.height(),collapsed?168:366);
        logs->setChecked(true);QTest::qWait(80);QVERIFY(card->logsVisible());QCOMPARE(card->layout()->count(),2);
    }
    void closedLogsIgnoreSavedLargeWindow(){
        QSettings settings(m_profile.path()+"/winixcopyrc",QSettings::IniFormat);
        settings.setValue("Window/NormalGeometry",QRect(64,64,900,640));
        settings.setValue("Window/LogsVisible",false);settings.setValue("Window/Maximized",true);settings.sync();
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);window.reveal(false);
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(250);
        QCOMPARE(window.width(),450);QVERIFY(!window.isMaximized());QCOMPARE(window.minimumSize(),window.maximumSize());
        window.updateJob("first",sample());QTRY_COMPARE(window.size(),QSize(450,366));
    }
    void newOperationDropsCancelledHistory(){
        WinixCopyLog::Writer old("Copy");old.item("file:///old.txt","file:///target.txt","File",1,"Cancelled");old.finish(1,"Cancelled");
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        auto data=sample();data["state"]="stopped";data["error"]=1;data["logPath"]=old.path();window.updateJob("cancelled",data);
        // The explicit item cancellation and native operation termination are
        // separate observed results; neither is an inventoried Pending row.
        QCOMPARE(window.logPresentation()["rows"].toInt(),2);
        window.reveal(false);window.close();QCOMPARE(window.cards.size(),0);QCOMPARE(window.logPresentation()["rows"].toInt(),0);
        window.updateJob("cancelled-again",data);
        window.updateJob("new",sample());QCOMPARE(window.cards.size(),1);QCOMPARE(window.logPresentation()["rows"].toInt(),0);QVERIFY(window.logPresentation()["path"].toString().isEmpty());
        window.removeJob("new");QVERIFY(!window.isVisible());QCOMPARE(window.logPresentation()["rows"].toInt(),0);
    }
    void newOperationStartsWithDefaultWindow_data(){
        QTest::addColumn<QString>("summary");QTest::addColumn<QString>("previousState");
        QTest::newRow("copy-after-resize")<<QString("Copying")<<QString("wide");
        QTest::newRow("move-after-maximize")<<QString("Moving")<<QString("maximized");
        QTest::newRow("delete-after-minimize")<<QString("Deleting")<<QString("minimized");
        QTest::newRow("trash-during-restore")<<QString("Moving to Trash")<<QString("restoring");
    }
    void newOperationStartsWithDefaultWindow(){
        QFETCH(QString,summary);QFETCH(QString,previousState);
        QSettings settings(m_profile.path()+"/winixcopyrc",QSettings::IniFormat);
        settings.setValue("Window/NormalGeometry",QRect(64,64,900,640));settings.setValue("Window/LogsVisible",true);settings.setValue("Window/Maximized",true);settings.sync();
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);window.updateJob("old",sample());
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(250);
        QTRY_COMPARE(window.width(),450);QTRY_COMPARE(window.height(),366);QVERIFY(!window.isMaximized());QVERIFY(!window.logPresentation()["visible"].toBool());
        auto *button=window.findChild<QPushButton*>("showLogsButton");QTest::mouseClick(button,Qt::LeftButton);
        window.resize(QSize(700,600).boundedTo(window.screen()->availableGeometry().size()));QTest::qWait(200);
        if(previousState=="maximized"||previousState=="restoring"){
            window.toggleMaximize();QTRY_VERIFY(window.isMaximized());QTest::qWait(250);
            if(previousState=="restoring")window.toggleMaximize();
        }else if(previousState=="minimized"){window.showMinimized();QTRY_VERIFY(window.isMinimized());}
        QTest::mouseClick(button,Qt::LeftButton);
        auto old=sample();old["state"]="stopped";old["error"]=1;window.updateJob("old",old);
        auto fresh=sample();fresh["summary"]=summary;window.updateJob("new",fresh);
        QTRY_VERIFY(!window.isMaximized()&&!window.isMinimized());QTest::qWait(300);
        QTRY_COMPARE(window.width(),450);QTRY_COMPARE(window.height(),366);
        button=window.cards["new"]->findChild<QPushButton*>("showLogsButton");QVERIFY(button);QVERIFY(!button->isChecked());QCOMPARE(button->text(),QString("Show logs"));QCOMPARE(window.cards.size(),1);
        // Updates, late log association, pause and reopening this same job do
        // not reset a user's choices within the current operation.
        QTest::mouseClick(button,Qt::LeftButton);window.resize(700,600);QTest::qWait(250);
        const auto chosen=window.size();fresh["percentage"]=60;fresh["state"]="paused";window.updateJob("new",fresh);
        window.hide();window.reveal();QTest::qWait(250);QCOMPARE(window.size(),chosen);QVERIFY(button->isChecked());
    }
    void newOperationRevealsWindow_data(){
        QTest::addColumn<QString>("previousState");QTest::addColumn<QString>("visibility");
        for(const QString &state:{"running","paused","stopped"})
            for(const QString &visibility:{"visible","minimized","hidden"})
                QTest::newRow(qPrintable(state+"-"+visibility))<<state<<visibility;
    }
    void newOperationRevealsWindow(){
        if(QGuiApplication::platformName().startsWith("wayland"))QSKIP("Wayland does not report minimized state through xdg_toplevel; verify it with the compositor probe.");
        QFETCH(QString,previousState);QFETCH(QString,visibility);
        QStringList commands;ProgressWindow window([&](QString token,QString action){commands<<token+":"+action;},[](bool){});
        window.setIntegrationState(true,true);auto old=sample();window.updateJob("old",old);
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *card=window.cards["old"];auto *logs=card->findChild<QPushButton*>("showLogsButton");
        QTest::mouseClick(logs,Qt::LeftButton);QVERIFY(logs->isChecked());
        old["state"]=previousState;old["error"]=previousState=="stopped"?1:0;window.updateJob("old",old);
        // Let native configure/activation replies settle before minimizing.
        QTest::qWait(350);
        if(visibility=="minimized"){window.showMinimized();QTRY_VERIFY(window.isMinimized());}
        else if(visibility=="hidden"){window.hide();QVERIFY(!window.isVisible());}
        // Progress/state reports for retained cards must respect the user's
        // choice to minimize/hide; a new token is the reveal trigger.
        const bool retained=window.cards.contains("old");
        if(retained){
            old["percentage"]=59;window.updateJob("old",old);QTest::qWait(250);
            if(visibility=="minimized")QVERIFY(window.isMinimized());
            else if(visibility=="hidden")QVERIFY(!window.isVisible());
        }
        auto fresh=sample(1);fresh["summary"]="Moving";window.updateJob("new",fresh);
        QTRY_VERIFY(window.isVisible()&&!window.isMinimized());QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::qWait(350);QVERIFY(window.isVisible()&&!window.isMinimized());
        QCOMPARE(window.cards.size(),retained?2:1);
        if(retained){QCOMPARE(card->data["state"].toString(),previousState);QVERIFY(logs->isChecked());}
        QVERIFY(!window.cards["new"]->logsVisible());QVERIFY(commands.isEmpty());
        // The same new task may subsequently be minimized or hidden again.
        window.showMinimized();QTRY_VERIFY(window.isMinimized());
        fresh["percentage"]=2;window.updateJob("new",fresh);QTest::qWait(250);QVERIFY(window.isMinimized());
        window.hide();fresh["state"]="paused";window.updateJob("new",fresh);QTest::qWait(250);QVERIFY(!window.isVisible());
    }
    void concurrentOperationsStayIndependent_data(){
        QTest::addColumn<bool>("darkTheme");QTest::addColumn<bool>("rtl");
        for(bool useDark:{true,false})for(bool rtl:{false,true})QTest::newRow(qPrintable(QString(useDark?"dark":"light")+(rtl?"-rtl":"-ltr")))<<useDark<<rtl;
    }
    void concurrentOperationsStayIndependent(){
        QFETCH(bool,darkTheme);QFETCH(bool,rtl);const auto original=qApp->palette();
        struct Restore {QPalette p;~Restore(){qApp->setPalette(p);}} restore{original};
        auto colors=original;colors.setColor(QPalette::Window,darkTheme?QColor("#2b2b2b"):Qt::white);colors.setColor(QPalette::WindowText,darkTheme?Qt::white:Qt::black);qApp->setPalette(colors);setTestTheme(darkTheme);
        QStringList commands;ProgressWindow window([&](QString token,QString action){commands<<token+":"+action;},[](bool){});
        window.setLayoutDirection(rtl?Qt::RightToLeft:Qt::LeftToRight);window.setIntegrationState(true,true);
        WinixCopyLog::Writer first("Copy"),second("Move");
        for(int i=0;i<180;++i){first.item(QString("file:///first-%1.txt").arg(i),QString("file:///out/first-%1.txt").arg(i),"File",1024,"Completed");second.item(QString("file:///second-%1.txt").arg(i),QString("file:///out/second-%1.txt").arg(i),"File",2048,"Completed");}
        QVERIFY(first.flush());QVERIFY(second.flush());
        for(int i=1;i<=5;++i){auto d=sample(i*10);d["state"]="paused";d["summary"]=i==2?"Moving":i==4?"Compressing":"Copying";if(i==3)d["logPath"]=first.path();if(i==5)d["logPath"]=second.path();window.updateJob(QString::number(i),d);}
        auto get=[&](int i){return window.cards[QString::number(i)];};
        for(int i:{1,2})get(i)->findChild<QAbstractButton*>("detailsButton")->setChecked(false);
        for(int i:{3,5})get(i)->findChild<QPushButton*>("showLogsButton")->setChecked(true);
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(180);
        auto *scroll=window.findChild<QScrollArea*>("operationsScrollArea");QVERIFY(scroll);auto *bar=scroll->verticalScrollBar();QVERIFY(bar->maximum()>0);
        QCOMPARE(window.findChildren<QWidget*>("fileLogPanel").size(),2);QCOMPARE(window.findChildren<QPushButton*>("showLogsButton").size(),5);
        QVERIFY(window.screen()->availableGeometry().contains(window.geometry()));const int expectedFrame=qMin(450+bar->sizeHint().width(),window.screen()->availableGeometry().width()-16);
        const int expectedContent=expectedFrame-2-bar->sizeHint().width();QCOMPARE(scroll->widget()->width(),expectedContent);
        QCOMPARE(scroll->viewport()->width(),expectedContent);QCOMPARE(window.width(),expectedFrame);
        auto *a=dynamic_cast<FileLogPanel*>(get(3)->findChild<QWidget*>("fileLogPanel"));auto *b=dynamic_cast<FileLogPanel*>(get(5)->findChild<QWidget*>("fileLogPanel"));QVERIFY(a&&b);
        // The separator sits inside the gap, clear of neighboring children's
        // fractional-scale clip rectangles (a line at y=0 can disappear).
        const auto separator=get(4)->grab().toImage();const auto dpr=get(4)->devicePixelRatioF();
        const QColor line=darkTheme?QColor("#484848"):qApp->palette().color(QPalette::Mid);int linePixels=0;
        for(int y=qFloor(3*dpr);y<=qCeil(5*dpr);++y)if(separator.pixelColor(qRound(10*dpr),y).rgba()==line.rgba())++linePixels;
        QCOMPARE(linePixels,1);
        if(const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");!dir.isEmpty()){QDir().mkpath(dir);window.grab().save(dir+QString("/five-%1-%2.png").arg(darkTheme?"dark":"light",rtl?"rtl":"ltr"));}
        QCOMPARE(a->model(),get(3)->logModel());QCOMPARE(b->model(),get(5)->logModel());QVERIFY(a->model()!=b->model());QCOMPARE(a->model()->path(),first.path());QCOMPARE(b->model()->path(),second.path());
        auto *view=dynamic_cast<LogTextView*>(a->findChild<QAbstractScrollArea*>("fileLogText"));QVERIFY(view);
        view->horizontalScrollBar()->setValue(80);view->verticalScrollBar()->setValue(12);
        const int logPosition=view->verticalScrollBar()->value();const int horizontalPosition=view->horizontalScrollBar()->value();
        get(3)->findChild<QAbstractButton*>("detailsButton")->setChecked(false);QTest::qWait(60);QVERIFY(get(3)->logsVisible());
        auto *handle=get(3)->findChild<QWidget*>("logHeightHandle");QVERIFY(handle);handle->setFocus();QTest::keyClick(handle,Qt::Key_Down);QTest::qWait(50);
        QCOMPARE(a->height(),240);QCOMPARE(b->height(),220);
        bar->setValue(650);const int oldPosition=bar->value();const QSize oldSize=window.size();
        window.updateJob("6",sample());QTest::qWait(100);QCOMPARE(window.size(),oldSize);QCOMPARE(bar->value(),oldPosition);QVERIFY(get(3)->logsVisible()&&get(5)->logsVisible());
        QCOMPARE(view->verticalScrollBar()->value(),logPosition);QCOMPARE(view->horizontalScrollBar()->value(),horizontalPosition);
        const int anchorOffset=get(3)->y()-bar->value();window.removeJob("1");QTest::qWait(80);QCOMPARE(get(3)->y()-bar->value(),anchorOffset);
        get(3)->findChild<QPushButton*>("showLogsButton")->setChecked(false);QTest::qWait(50);QVERIFY(get(5)->logsVisible());
        get(3)->findChild<QPushButton*>("showLogsButton")->setChecked(true);QTest::qWait(50);QCOMPARE(a->height(),240);QCOMPARE(view->verticalScrollBar()->value(),logPosition);
        get(2)->findChild<QAbstractButton*>("pauseButton")->click();QCOMPARE(commands.size(),1);QCOMPARE(commands.last(),QString("2:resume"));
        get(4)->findChild<QAbstractButton*>("cancelButton")->click();QCOMPARE(commands.size(),2);QCOMPARE(commands.last(),QString("4:cancel"));
        for(int i=7;i<=20;++i)window.updateJob(QString::number(i),sample());QTest::qWait(100);QVERIFY(window.screen()->availableGeometry().contains(window.geometry()));QCOMPARE(window.findChildren<QWidget*>("fileLogPanel").size(),2);
        bar->setValue(bar->maximum());QTest::qWait(40);auto *last=get(20);QVERIFY(last->mapTo(scroll->viewport(),last->rect().bottomLeft()).y()<scroll->viewport()->height());
        const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");if(!dir.isEmpty()){QDir().mkpath(dir);bar->setValue(get(3)->y());QTest::qWait(50);window.grab().save(dir+QString("/concurrent-%1-%2.png").arg(darkTheme?"dark":"light",rtl?"rtl":"ltr"));}
        first.finish(0,{});second.finish(0,{});
    }
    void integratedLogEdgeKeepsIndependentHeights_data(){
        QTest::addColumn<int>("count");QTest::newRow("one")<<1;QTest::newRow("three")<<3;
    }
    void integratedLogEdgeKeepsIndependentHeights(){
        QFETCH(int,count);ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        for(int i=0;i<count;++i){window.updateJob(QString::number(i),sample());window.cards[QString::number(i)]->findChild<QPushButton*>("showLogsButton")->setChecked(true);}
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(80);
        auto *first=window.cards["0"];auto *pane=first->findChild<QWidget*>("fileLogPanel");auto *edge=first->findChild<QWidget*>("logHeightHandle");
        QMap<JobCard*,int> others;for(auto *c:window.cards)if(c!=first)others[c]=c->findChild<QWidget*>("fileLogPanel")->height();
        const int before=pane->height();QTest::mousePress(edge,Qt::LeftButton,Qt::NoModifier,QPoint(edge->width()/2,2));
        QTest::mouseMove(edge,QPoint(edge->width()/2,42));QTest::mouseRelease(edge,Qt::LeftButton,Qt::NoModifier,QPoint(edge->width()/2,2));QTest::qWait(50);
        QCOMPARE(pane->height(),before+40);QCOMPARE(layoutProblem(window),QString());
        QTest::keyClick(edge,Qt::Key_Home);QTest::qWait(40);QCOMPARE(pane->height(),160);QCOMPARE(layoutProblem(window),QString());
        QTest::mouseDClick(edge,Qt::LeftButton,Qt::NoModifier,QPoint(edge->width()/2,2));QTest::qWait(40);QCOMPARE(pane->height(),220);QCOMPARE(layoutProblem(window),QString());
        for(auto it=others.cbegin();it!=others.cend();++it)QCOMPARE(it.key()->findChild<QWidget*>("fileLogPanel")->height(),it.value());
        window.toggleMaximize();QTest::qWait(250);QVERIFY(window.isMaximized());
        QTest::keyClick(edge,Qt::Key_Home);QTest::qWait(250);QVERIFY(!window.isMaximized());
        QCOMPARE(pane->height(),160);QCOMPARE(layoutProblem(window),QString());
        if(count==1&&first->height()+32<=window.screen()->availableGeometry().height()-16)QCOMPARE(window.logPresentation()["scrollMaximum"].toInt(),0);
    }
    void twoPartLayoutAcrossTransitions_data(){
        QTest::addColumn<int>("count");QTest::addColumn<int>("pattern");QTest::addColumn<bool>("light");
        for(int count:{1,3,5})for(int pattern:{0,1,2})for(bool light:{false,true})
            QTest::newRow(qPrintable(QString("%1-jobs-pattern%2-%3").arg(count).arg(pattern).arg(light?"light":"dark")))<<count<<pattern<<light;
    }
    void twoPartLayoutAcrossTransitions(){
        QFETCH(int,count);QFETCH(int,pattern);QFETCH(bool,light);
        const auto original=qApp->palette();struct Restore{QPalette p;~Restore(){qApp->setPalette(p);}} restore{original};
        auto palette=original;palette.setColor(QPalette::Window,light?Qt::white:QColor("#2b2b2b"));palette.setColor(QPalette::WindowText,light?Qt::black:Qt::white);qApp->setPalette(palette);setTestTheme(!light);
        QStringList commands;ProgressWindow window([&](QString token,QString action){commands<<token+":"+action;},[](bool){});window.setIntegrationState(true,true);
        for(int i=0;i<count;++i){auto d=sample(10+i);d["state"]="paused";window.updateJob(QString::number(i),d);auto *c=window.cards[QString::number(i)];
            if(i%3==1)c->findChild<QAbstractButton*>("detailsButton")->setChecked(false);
            c->findChild<QPushButton*>("showLogsButton")->setChecked(pattern==0||i==0||(pattern==1&&i%2==0));}
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(80);QTRY_COMPARE(layoutProblem(window),QString());
        const auto area=window.screen()->availableGeometry().adjusted(8,8,-8,-8);
        for(const QSize size:{QSize(450,360),QSize(qMin(900,area.width()),area.height()),QSize(450,400)}){
            window.resize(size);QTest::qWait(40);QTRY_COMPARE(layoutProblem(window),QString());}
        // Resize just one lower part; other visible logs retain their actual heights.
        auto *first=window.cards["0"];QMap<JobCard*,int> otherHeights;
        for(auto *c:window.cards)if(c!=first&&c->logsVisible())otherHeights[c]=c->findChild<QWidget*>("fileLogPanel")->height();
        auto *edge=first->findChild<QWidget*>("logHeightHandle");const int old=first->findChild<QWidget*>("fileLogPanel")->height();
        QTest::keyClick(edge,Qt::Key_Down);QTest::qWait(40);QCOMPARE(first->findChild<QWidget*>("fileLogPanel")->height(),old+20);
        for(auto it=otherHeights.cbegin();it!=otherHeights.cend();++it)QCOMPARE(it.key()->findChild<QWidget*>("fileLogPanel")->height(),it.value());
        QTRY_COMPARE(layoutProblem(window),QString());
        first->findChild<QAbstractButton*>("pauseButton")->click();QCOMPARE(commands.last(),QString("0:resume"));
        auto d=sample(25);window.updateJob("0",d);QTest::qWait(30);QTRY_COMPARE(layoutProblem(window),QString());
        d["state"]="paused";window.updateJob("0",d);QTest::qWait(30);QTRY_COMPARE(layoutProblem(window),QString());
        first->findChild<QAbstractButton*>("detailsButton")->setChecked(false);QTest::qWait(30);QTRY_COMPARE(layoutProblem(window),QString());
        first->findChild<QAbstractButton*>("detailsButton")->setChecked(true);QTest::qWait(30);QTRY_COMPARE(layoutProblem(window),QString());
        if(count>1){
            auto *last=window.cards[QString::number(count-1)];last->findChild<QAbstractButton*>("cancelButton")->click();QVERIFY(commands.last().endsWith(":cancel"));
            window.removeJob(QString::number(count-1));QTest::qWait(40);QTRY_COMPARE(layoutProblem(window),QString());
            for(int i=count-2;i>0;--i){auto finished=sample(100);finished["state"]="stopped";window.updateJob(QString::number(i),finished);window.removeJob(QString::number(i));QTest::qWait(30);QTRY_COMPARE(layoutProblem(window),QString());}
        }
        // One surviving log must own all added frame height, including maximum size.
        window.resize(qMin(900,area.width()),area.height());QTest::qWait(40);QTRY_COMPARE(layoutProblem(window),QString());
        auto *maximize=window.findChild<QAbstractButton*>("maximizeButton");maximize->click();QTest::qWait(250);QVERIFY(window.isMaximized());QTRY_COMPARE(layoutProblem(window),QString());
        maximize->click();QTest::qWait(250);QVERIFY(!window.isMaximized());QTRY_COMPARE(layoutProblem(window),QString());
        maximize->click();QTest::qWait(250);first->findChild<QPushButton*>("showLogsButton")->setChecked(false);QTest::qWait(300);
        QVERIFY(!window.isMaximized());QCOMPARE(window.height(),366);QTRY_COMPARE(layoutProblem(window),QString());
        window.resize(window.width(),area.height());QTest::qWait(40);QCOMPARE(window.height(),366);QTRY_COMPARE(layoutProblem(window),QString());
        first->findChild<QAbstractButton*>("detailsButton")->setChecked(false);QTest::qWait(40);QCOMPARE(window.height(),168);QTRY_COMPARE(layoutProblem(window),QString());
        window.updateJob("fresh",sample());QTest::qWait(40);QTRY_COMPARE(layoutProblem(window),QString());
        QVERIFY(window.height()>366);window.removeJob("fresh");QTest::qWait(40);QTRY_COMPARE(layoutProblem(window),QString());
        first->findChild<QPushButton*>("showLogsButton")->setChecked(true);QTest::qWait(40);QTRY_COMPARE(layoutProblem(window),QString());
    }
    void nestedLogWheelContinuesOperationsList(){
        WinixCopyLog::Writer records("Copy");for(int i=0;i<100;++i)records.item(QString("file:///s/%1").arg(i),QString("file:///d/%1").arg(i),"File",1,"Completed");QVERIFY(records.flush());
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);auto d=sample();d["logPath"]=records.path();window.updateJob("first",d);window.updateJob("second",sample());
        auto *card=window.cards["first"];card->findChild<QAbstractButton*>("detailsButton")->setChecked(false);card->findChild<QPushButton*>("showLogsButton")->setChecked(true);
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(250);window.resize(500,450);QTest::qWait(150);
        auto *outer=window.findChild<QScrollArea*>("operationsScrollArea");auto *view=dynamic_cast<LogTextView*>(card->findChild<QAbstractScrollArea*>("fileLogText"));QVERIFY(outer&&view);auto *bar=outer->verticalScrollBar();auto *inside=view->verticalScrollBar();QVERIFY2(inside->maximum()>0&&bar->maximum()>0,qPrintable(QString("outer=%1 inner=%2 window=%3x%4 card=%5 view=%6").arg(bar->maximum()).arg(inside->maximum()).arg(window.width()).arg(window.height()).arg(card->height()).arg(view->height())));
        bar->setValue(0);inside->setValue(0);
        const auto wheel=[&](int delta){const QPointF local(40,60);QWheelEvent e(local,view->viewport()->mapToGlobal(local.toPoint()),QPoint(),QPoint(0,delta),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);QApplication::sendEvent(view->viewport(),&e);QTest::qWait(20);};
        wheel(-120);QVERIFY(inside->value()>0);QCOMPARE(bar->value(),0);
        inside->setValue(inside->maximum());wheel(-120);QVERIFY(bar->value()>0);
        const int before=bar->value();inside->setValue(0);wheel(120);QVERIFY(bar->value()<before);
        records.finish(0,{});
    }
    void automaticHeightCapAndManualOverride_data(){
        QTest::addColumn<bool>("withLog");QTest::newRow("expanded-log")<<true;QTest::newRow("closed-logs")<<false;
    }
    void automaticHeightCapAndManualOverride(){
        QFETCH(bool,withLog);ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);auto data=sample();data["state"]="paused";window.updateJob("1",data);QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(200);
        const auto work=window.screen()->availableGeometry();const auto safe=work.adjusted(8,8,-8,-8);const int cap=qMin(safe.height(),work.height()*4/5);
        auto *scroll=window.findChild<QScrollArea*>("operationsScrollArea");auto *first=window.cards["1"];
        if(withLog){first->findChild<QPushButton*>("showLogsButton")->setChecked(true);const int desired=work.height()*86/100;const bool compact=desired<526;if(compact)first->findChild<QAbstractButton*>("detailsButton")->setChecked(false);first->setLogHeight(desired-(compact?168:366));}
        else {int count=1;while(scroll->verticalScrollBar()->maximum()==0&&count<12){window.updateJob(QString::number(++count),data);QTest::qWait(30);}if(scroll->widget()->height()+32>safe.height())window.cards[QString::number(count)]->findChild<QAbstractButton*>("detailsButton")->setChecked(false);}
        QTest::qWait(120);QCOMPARE(window.height(),cap);QVERIFY(scroll->verticalScrollBar()->maximum()>0);
        const int wanted=qMin(safe.height(),work.height()*9/10);window.resize(window.width(),wanted);QTest::qWait(150);
        QCOMPARE(window.height(),withLog?wanted:qMin(wanted,scroll->widget()->height()+32));QCOMPARE(scroll->widget()->height()<scroll->viewport()->height(),false);
        const int chosen=window.height();auto update=data;update["percentage"]=62;window.updateJob("1",update);QTest::qWait(60);QCOMPARE(window.height(),chosen);
        if(withLog){window.toggleMaximize();QTRY_VERIFY(window.isMaximized());QTest::qWait(250);QCOMPARE(scroll->widget()->height(),scroll->viewport()->height());QCOMPARE(scroll->verticalScrollBar()->maximum(),0);first->findChild<QPushButton*>("showLogsButton")->setChecked(false);QTRY_VERIFY(!window.isMaximized());QTRY_VERIFY(scroll->widget()->height()==scroll->viewport()->height());}
        window.clearJobs();window.updateJob("fresh",data);QTest::qWait(100);QCOMPARE(window.height(),366);QVERIFY(!window.logPresentation()["manualSize"].toBool());
    }
    void automaticCapReturnsAfterContentShrinks(){
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);window.updateJob("first",sample());
        auto *first=window.cards["first"];first->findChild<QPushButton*>("showLogsButton")->setChecked(true);QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(250);
        first->setLogHeight(500);window.updateJob("second",sample());window.updateJob("third",sample());QTest::qWait(150);
        const int cap=window.screen()->availableGeometry().height()*4/5;auto *scroll=window.findChild<QScrollArea*>("operationsScrollArea");QCOMPARE(window.height(),cap);QVERIFY(scroll->verticalScrollBar()->maximum()>0);
        window.removeJob("third");window.removeJob("second");first->setLogHeight(160);QTest::qWait(150);
        const int expected=qMin(cap,526);QCOMPARE(window.height(),expected);QCOMPARE(scroll->verticalScrollBar()->maximum(),0);QVERIFY(!scroll->verticalScrollBar()->isVisible());
        first->findChild<QPushButton*>("showLogsButton")->setChecked(false);QTest::qWait(100);QCOMPARE(window.size(),QSize(450,366));
    }
    void completedCardsReleaseOuterScrollBar_data(){
        QTest::addColumn<QString>("mode");QTest::addColumn<int>("remaining");
        for(const QString &mode:{"automatic","manual","maximized","oversized-log"})for(int remaining:{1,2})
            QTest::newRow(qPrintable(mode+"-"+QString::number(remaining)))<<mode<<remaining;
    }
    void completedCardsReleaseOuterScrollBar(){
        QFETCH(QString,mode);QFETCH(int,remaining);
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        for(int i=1;i<=3;++i){auto d=sample();d["state"]="paused";window.updateJob(QString::number(i),d);}
        auto *first=window.cards["1"];first->findChild<QPushButton*>("showLogsButton")->setChecked(true);
        // Leave a second compact card in the two-operation case. Together with
        // the manually enlarged log it still fits the display after expiry.
        if(remaining==2)window.cards["2"]->findChild<QAbstractButton*>("detailsButton")->setChecked(false);
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(250);
        const auto available=window.screen()->availableGeometry().adjusted(8,8,-8,-8);
        const int automaticLimit=window.screen()->availableGeometry().height()*4/5;
        const int manualHeight=qMin(available.height(),window.screen()->availableGeometry().height()*9/10);
        if(mode=="automatic"&&remaining==2)first->findChild<QAbstractButton*>("detailsButton")->setChecked(false);
        const int logHeight=mode=="oversized-log"?available.height()-80:qMax(160,(mode=="automatic"?automaticLimit:manualHeight)-(remaining==2&&mode!="automatic"?520:380));
        first->setLogHeight(logHeight);QTest::qWait(80);
        if(mode=="manual"||mode=="oversized-log")window.resize(qMin(900,available.width()),manualHeight);
        else if(mode=="maximized")window.toggleMaximize();
        QTest::qWait(300);
        auto *scroll=window.findChild<QScrollArea*>("operationsScrollArea");auto *bar=scroll->verticalScrollBar();
        QVERIFY(bar->isVisible());QVERIFY(bar->maximum()>0);
        const int originalWidth=scroll->widget()->width(),originalLog=first->findChild<QWidget*>("fileLogPanel")->height();
        const int originalFrameHeight=window.height();bar->setValue(bar->maximum());
        for(int i=3;i>remaining;--i){const QString token=QString::number(i);auto finished=window.cards[token]->data;finished["state"]="stopped";finished["percentage"]=100;window.updateJob(token,finished);
            QTimer::singleShot(35,&window,[&window,token]{window.expireJob(token);});QTRY_VERIFY(!window.cards.contains(token));}
        QTest::qWait(180);
        QCOMPARE(first->logPresentation()["height"].toInt(),logHeight);QVERIFY(first->logsVisible());Q_UNUSED(originalLog);
        if(mode=="oversized-log"){
            QVERIFY(scroll->widget()->height()>available.height()-32);QVERIFY(bar->isVisible());QVERIFY(bar->maximum()>0);QCOMPARE(window.height(),originalFrameHeight);
        }else{
            QVERIFY2(scroll->widget()->height()<=scroll->viewport()->height(),qPrintable(QString("content %1, viewport %2, frame %3, screen %4").arg(scroll->widget()->height()).arg(scroll->viewport()->height()).arg(window.height()).arg(available.height())));
            QCOMPARE(bar->maximum(),0);QVERIFY(!bar->isVisible());QCOMPARE(window.logPresentation()["scrollGutter"].toInt(),0);
            if(mode!="maximized"){QCOMPARE(scroll->widget()->width(),originalWidth);QVERIFY(window.height()<=available.height());}
            if(mode=="manual"){QVERIFY(window.height()<=originalFrameHeight);QCOMPARE(scroll->viewport()->height(),scroll->widget()->height());}
            // The scrollbar returns when another large card needs it, then
            // leaves again, without progressively consuming content width.
            window.updateJob("new",sample());QTest::qWait(60);QVERIFY(bar->maximum()>0);
            window.removeJob("new");QTest::qWait(80);QCOMPARE(bar->maximum(),0);QVERIFY(!bar->isVisible());
            if(mode!="maximized")QCOMPARE(scroll->widget()->width(),originalWidth);
        }
        const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");if(!dir.isEmpty()){QDir().mkpath(dir);window.grab().save(dir+QString("/expiry-%1-%2.png").arg(mode).arg(remaining));}
    }
    void reducedContentReleasesOuterScrollBar_data(){
        QTest::addColumn<bool>("collapse");QTest::newRow("shorter-log")<<false;QTest::newRow("collapsed-details")<<true;
    }
    void reducedContentReleasesOuterScrollBar(){
        QFETCH(bool,collapse);ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        window.updateJob("first",sample());window.updateJob("second",sample());auto *first=window.cards["first"];
        first->findChild<QPushButton*>("showLogsButton")->setChecked(true);QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(250);
        const auto available=window.screen()->availableGeometry().adjusted(8,8,-8,-8);
        if(collapse)first->setLogHeight(160);
        else {first->findChild<QAbstractButton*>("detailsButton")->setChecked(false);first->setLogHeight(available.height()-300);}
        QTest::qWait(60);window.resize(qMin(700,available.width()),qMin(available.height(),window.screen()->availableGeometry().height()*9/10));QTest::qWait(200);
        auto *scroll=window.findChild<QScrollArea*>("operationsScrollArea");QVERIFY(scroll->verticalScrollBar()->maximum()>0);const int beforeWidth=scroll->widget()->width();
        if(collapse)first->findChild<QAbstractButton*>("detailsButton")->setChecked(false);else first->setLogHeight(qMax(160,available.height()-600));
        QTRY_COMPARE(scroll->verticalScrollBar()->maximum(),0);QVERIFY(!scroll->verticalScrollBar()->isVisible());QCOMPARE(scroll->widget()->width(),beforeWidth);
        QVERIFY(window.height()<=available.height());QVERIFY(first->logsVisible());
    }
    void horizontalResizeKeepsAutomaticHeight(){
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);for(int i=1;i<=3;++i)window.updateJob(QString::number(i),sample());
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(250);window.resize(qMin(1000,window.screen()->availableGeometry().width()-16),window.height());QTest::qWait(180);
        QVERIFY(window.logPresentation()["manualSize"].toBool());QVERIFY(!window.logPresentation()["manualHeight"].toBool());window.removeJob("3");window.removeJob("2");QTest::qWait(150);QCOMPARE(window.height(),366);
    }
    void completedOpenLogSurvivesExpiryAndNewJobs(){
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);auto data=sample();window.updateJob("reading",data);
        auto *card=window.cards["reading"];auto *logs=card->findChild<QPushButton*>("showLogsButton");logs->setChecked(true);
        data["state"]="stopped";data["percentage"]=100;window.updateJob("reading",data);window.expireJob("reading");QVERIFY(window.cards.contains("reading"));
        window.updateJob("new",sample());QVERIFY(window.cards.contains("reading"));QVERIFY(card->logsVisible());
        logs->setChecked(false);QTRY_VERIFY(!window.cards.contains("reading"));QVERIFY(window.cards.contains("new"));
        window.updateJob("closed",data);window.expireJob("closed");QVERIFY(!window.cards.contains("closed"));
    }
    void liveThemeChanges_data() {
        QTest::addColumn<bool>("initialDark");
        QTest::addColumn<QString>("state");
        for(bool initialDark:{true,false})for(const QString &state:{"running","paused","error","collapsed","idle"})
            QTest::newRow(qPrintable(QString(initialDark?"dark-":"light-")+state))<<initialDark<<state;
    }
    void liveThemeChanges() {
        QFETCH(bool,initialDark);
        QFETCH(QString,state);
        const QPalette original=qApp->palette();
        struct RestorePalette {
            QPalette colors;
            ~RestorePalette(){qApp->setPalette(colors);}
        } restore{original};
        auto setTheme=[&](bool useDark) {
            auto colors=original;
            colors.setColor(QPalette::Window,useDark?QColor("#2b2b2b"):QColor("#ffffff"));
            colors.setColor(QPalette::WindowText,useDark?Qt::white:Qt::black);
            colors.setColor(QPalette::Text,useDark?Qt::white:Qt::black);
            qApp->setPalette(colors);
            setTestTheme(useDark);
            QCoreApplication::processEvents();
        };
        setTheme(initialDark);
        ProgressWindow window([](auto,auto){},[](bool){});
        window.setIntegrationState(true,state!="idle");
        if(state!="idle") {
            auto data=sample();
            if(state=="paused")data["state"]="paused";
            if(state=="error") {data["state"]="stopped";data["error"]=5;data["body"]="The destination is not writable.";}
            window.updateJob("fixture",data);
        }
        window.reveal(false);
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        if(state=="collapsed")QTest::mouseClick(window.findChild<QAbstractButton*>("detailsButton"),Qt::LeftButton);
        for(bool useDark:{initialDark,!initialDark,initialDark,!initialDark}) {
            setTheme(useDark);
            const QColor ink=useDark?QColor("#ffffff"):qApp->palette().color(QPalette::WindowText);
            const auto rendered=window.grab().toImage();
            QCOMPARE(rendered.pixelColor(qRound(220*window.devicePixelRatioF()),qRound(15*window.devicePixelRatioF())),
                     useDark?QColor("#1c2127"):qApp->palette().color(QPalette::Window));
            int visibleLabels=0;
            for(auto *label:window.findChildren<QLabel*>())if(label->isVisible()&&!label->text().isEmpty()) {
                ++visibleLabels;
                const bool error=state=="error"&&label->text()=="The destination is not writable.";
                const QColor expected=error?(useDark?QColor("#f28b82"):WinixExplorer::Colors::semantic("negative",qApp->palette())):ink;
                QCOMPARE(label->palette().color(QPalette::WindowText),expected);
                QVERIFY2(inkCoverage(label->grab().toImage(),expected)>5,
                         qPrintable(QString("Unreadable text: %1").arg(label->text())));
            }
            QVERIFY(visibleLabels>=3);
            if(const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");!dir.isEmpty()) {
                QDir().mkpath(dir);
                QVERIFY(window.grab().save(dir+QString("/theme-%1-start-%2-%3.png").arg(state,initialDark?"dark":"light",useDark?"dark":"light")));
            }
        }
    }
    void compactReferenceGeometry() {
        ProgressWindow window([](auto,auto){},[](bool){});
        window.setIntegrationState(true,true);window.updateJob("fixture",sample());window.reveal(false);
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::qWait(300); // Include the compositor's asynchronous configure reply.
        QCOMPARE(window.width(),450);
        QCOMPARE(window.grab().toImage().pixelColor(220,15),QColor("#1c2127"));
        QCOMPARE(window.height(),366);
        QVERIFY(window.windowFlags().testFlag(Qt::FramelessWindowHint));
        auto *graph=window.findChild<QWidget*>("speedGraph");QVERIFY(graph);QCOMPARE(graph->height(),100);
        QCOMPARE(graph->width(),280);
        auto *ring=window.findChild<QWidget*>("progressRing");QVERIFY(ring);QCOMPARE(ring->size(),QSize(100,100));
        QVERIFY(ring->mapTo(&window,ring->rect().topRight()).x()<graph->mapTo(&window,QPoint()).x());
        QVERIFY(!window.findChild<QLabel*>("percentage")->isVisible());
        auto *file=window.findChild<QLabel*>("fileName");QVERIFY(file);QCOMPARE(file->text(),QString("HBCD_PE_x64.iso"));
        QVERIFY(window.findChildren<QProgressBar*>().isEmpty());
        for(auto *checkbox:window.findChildren<QCheckBox*>())QVERIFY(!checkbox->isVisible());
        auto *details=window.findChild<QAbstractButton*>("detailsButton");QVERIFY(details);
        QTest::mouseClick(details,Qt::LeftButton);QCoreApplication::processEvents();
        QTest::qWait(300);
        QTRY_COMPARE(window.height(),168);QCOMPARE(graph->height(),12);QCOMPARE(graph->width(),396);
        QVERIFY(!ring->isVisible());
        auto *percentage=window.findChild<QLabel*>("percentage");QVERIFY(percentage->isVisible());
        QVERIFY2(percentage->height()>=percentage->fontMetrics().height(),"Compact percentage clips the font ascent/descent");
        QVERIFY(details->mapTo(&window,details->rect().bottomLeft()).y()>=window.height()-36);
        QTest::mouseClick(details,Qt::LeftButton);QCoreApplication::processEvents();
        QTest::qWait(300);
        QTRY_COMPARE(window.height(),366);QCOMPARE(graph->height(),100);QVERIFY(ring->isVisible());
    }
    void expandedTransferDetails() {
        ProgressWindow window([](auto,auto){},[](bool){});
        auto data=sample(58);data["totalFiles"]=12;data["processedFiles"]=9;
        data["totalBytes"]=2.0*1024*1024*1024;data["processedBytes"]=750.0*1024*1024;
        window.setIntegrationState(true,true);window.updateJob("fixture",data);
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto details=window.findChild<QWidget*>("operationDetails");QVERIFY(details);
        const QStringList ids{"transferSize","itemProgress","timeRemaining","duration","sourcePath","destinationPath"};
        int previousY=-1,valueX=-1;
        for(const auto &id:ids) {
            auto *label=details->findChild<QLabel*>(id);QVERIFY(label);QVERIFY(label->isVisible());
            QVERIFY(label->y()>previousY);previousY=label->y();
            if(valueX<0)valueX=label->x();else QCOMPARE(label->x(),valueX);
        }
        QCOMPARE(details->findChild<QLabel*>("transferSize")->text(),QString("750 MB of 2.00 GB"));
        QCOMPARE(details->findChild<QLabel*>("itemProgress")->text(),QString("9 of 12 files"));
        QCOMPARE(details->findChild<QLabel*>("sourcePath")->text(),QString("/home/example/Downloads"));
        QCOMPARE(details->findChild<QLabel*>("destinationPath")->text(),QString("/tmp/Winix Copy test"));
        QVERIFY(!details->findChild<QLabel*>("transferSpeed"));
        auto *speed=window.findChild<QLabel*>("transferSpeed");QVERIFY(speed);QCOMPARE(speed->text(),QString("Speed: Measuring…"));
        // The number inside the graph must follow its animated tip, not a held report.
        auto *graph=static_cast<SpeedGraph*>(window.findChild<QWidget*>("speedGraph"));
        const QString initial=speed->text();graph->updateData(data,50.0*1024*1024);
        QTest::qWait(250);QVERIFY(speed->text()!=initial);
        QCOMPARE(window.cards["fixture"]->presentation()["speedText"].toString(),speed->text());
        data["state"]="paused";window.updateJob("fixture",data);QCOMPARE(speed->text(),QString("Speed: Paused"));
        if(const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");!dir.isEmpty()) {
            QDir().mkpath(dir);QVERIFY(window.grab().save(dir+"/transfer-details.png"));
        }
    }
    void currentItemAboveGraph_data() {
        QTest::addColumn<QString>("operation");QTest::addColumn<QString>("caption");
        QTest::newRow("copy")<<QString("Copying")<<QString("Now copying:");
        QTest::newRow("move")<<QString("Moving")<<QString("Now moving:");
        QTest::newRow("lowercase")<<QString("moving")<<QString("Now moving:");
        QTest::newRow("delete")<<QString("Deleting")<<QString("Current item:");
        QTest::newRow("remove")<<QString("Removing")<<QString("Current item:");
        QTest::newRow("unknown")<<QString("File operation")<<QString("Current item:");
    }
    void currentItemAboveGraph() {
        QFETCH(QString,operation);QFETCH(QString,caption);
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        auto data=sample();const QString name="Project_"+QString(60,'x')+"_النسخة النهائية_archive.tar.gz";
        data["summary"]=operation;data["value1"]="/tmp/"+name;data["value2"]="/tmp/Backup/"+name;
        window.updateJob("fixture",data);QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *file=window.findChild<QLabel*>("fileName");QVERIFY(file);
        auto *title=window.findChild<QLabel*>("currentItemCaption");QVERIFY(title);
        auto *item=window.findChild<QWidget*>("currentItem");QVERIFY(item);
        auto *graph=window.findChild<QWidget*>("speedGraph");QVERIFY(graph);
        auto *details=window.findChild<QWidget*>("operationDetails");QVERIFY(details);
        QVERIFY(!details->findChild<QLabel*>("fileName"));
        QCOMPARE(title->text(),caption);QCOMPARE(file->text(),name);QCOMPARE(file->toolTip(),name);
        QCOMPARE(file->textFormat(),Qt::PlainText);QVERIFY(file->property("elideMiddle").toBool());
        QVERIFY(file->fontMetrics().horizontalAdvance(name)>file->width());
        const QString elided=file->fontMetrics().elidedText(name,Qt::ElideMiddle,file->width());
        QVERIFY(elided.startsWith("Project_"));QVERIFY(elided.endsWith(".tar.gz"));QVERIFY(elided!=name);
        QCOMPARE(item->mapTo(&window,QPoint()).x(),graph->mapTo(&window,QPoint()).x());
        QVERIFY(item->mapTo(&window,item->rect().bottomLeft()).y()<graph->mapTo(&window,QPoint()).y());
        auto *ring=window.findChild<QWidget*>("progressRing");QVERIFY(ring);
        QCOMPARE(ring->mapTo(&window,QPoint()).y(),graph->mapTo(&window,QPoint()).y());
        QHelpEvent hover(QEvent::ToolTip,file->rect().center(),file->mapToGlobal(file->rect().center()));
        QCoreApplication::sendEvent(file,&hover);QCOMPARE(QToolTip::text(),name);QToolTip::hideText();
        const auto shown=window.cards["fixture"]->presentation();
        QCOMPARE(shown["currentItemCaption"].toString(),caption);QCOMPARE(shown["currentItemName"].toString(),name);
        if(const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");!dir.isEmpty()) {
            QDir().mkpath(dir);QVERIFY(window.grab().save(dir+"/item-"+operation+".png"));
        }
        data["summary"]="Moving";data["value1"]="smb://server/share/next%20file.pdf";
        window.updateJob("fixture",data);QCOMPARE(title->text(),QString("Now moving:"));
        QCOMPARE(file->text(),QString("next file.pdf"));QCOMPARE(file->toolTip(),file->text());
        auto *toggle=window.findChild<QAbstractButton*>("detailsButton");QVERIFY(toggle);
        QTest::mouseClick(toggle,Qt::LeftButton);QVERIFY(!item->isVisible());
        QTest::mouseClick(toggle,Qt::LeftButton);QVERIFY(item->isVisible());
        data["summary"]="";data["value1"]="";window.updateJob("fixture",data);
        QCOMPARE(title->text(),QString("Current item:"));QCOMPARE(file->text(),QString("—"));
    }
    void unknownTotalsAndRemotePaths() {
        ProgressWindow window([](auto,auto){},[](bool){});
        auto data=sample(0);data["totalFiles"]=0;data["processedFiles"]=0;data["totalBytes"]=0;
        data["value1"]="smb://alice:secret@server/share/Arabic%20files/report.pdf?token=private#fragment";
        data["value2"]="";data["destination"]="file:///media/Backup/Reports";
        window.updateJob("fixture",data);
        QCOMPARE(window.findChild<QLabel*>("transferSize")->text(),QString("Calculating…"));
        QCOMPARE(window.findChild<QLabel*>("itemProgress")->text(),QString("Calculating…"));
        auto *source=window.findChild<QLabel*>("sourcePath");
        QCOMPARE(source->text(),QString("smb://alice@server/share/Arabic files"));
        QCOMPARE(source->toolTip(),source->text());
        QCOMPARE(window.findChild<QLabel*>("destinationPath")->text(),QString("/media/Backup/Reports"));
        data["processedBytes"]=1024;data["processedFiles"]=3;window.updateJob("fixture",data);
        QCOMPARE(window.findChild<QLabel*>("transferSize")->text(),QString("1.00 KB of unknown"));
        QCOMPARE(window.findChild<QLabel*>("itemProgress")->text(),QString("3 files"));
    }
    void graphBoundaryMatchesPercent_data() {
        QTest::addColumn<int>("percent");
        for(int value:{0,9,24,58,92,100})QTest::newRow(qPrintable(QString::number(value)))<<value;
    }
    void graphBoundaryMatchesPercent() {
        QFETCH(int,percent);
        SpeedGraph graph;graph.resize(396,100);graph.show();
        for(int p=0;p<=percent;++p)graph.updateData(sample(p));
        QTest::qWait(900);
        QCoreApplication::processEvents();auto image=graph.grab().toImage();
        if(const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");!dir.isEmpty()) {
            QDir().mkpath(dir);image.save(dir+QString("/graph-%1.png").arg(percent));
        }
        int last=-1;
        for(int x=2;x<image.width()-2;++x)if(blue(image.pixelColor(x,70)))last=x;
        if(percent==0)QVERIFY(last<0);
        else QVERIFY2(std::abs(last-qRound((image.width()-1)*percent/100.0))<=3,qPrintable(QString("filled edge=%1, percent=%2").arg(last).arg(percent)));
        if(percent>10&&percent<95) {
            const int interior=qRound((image.width()-1)*(percent-3)/100.0);
            QVERIFY(blue(image.pixelColor(interior,45)));
            QVERIFY(!blue(image.pixelColor(qRound((image.width()-1)*(percent+3)/100.0),70)));
        }
    }
    void changingEstimatesAndPause() {
        SpeedGraph graph;graph.resize(396,100);graph.show();
        for(int p=0;p<=58;++p)graph.updateData(sample(p));
        graph.updateData(sample(24));auto paused=sample(24);paused["state"]="paused";paused["speed"]=0;graph.updateData(paused);
        auto image=graph.grab().toImage();QVERIFY(pauseColor(image.pixelColor(80,50)));QVERIFY(!pauseColor(image.pixelColor(150,70)));
        auto error=sample(24);error["state"]="stopped";error["error"]=5;graph.updateData(error);image=graph.grab().toImage();
        const auto color=image.pixelColor(80,50);QVERIFY(color.red()>150&&color.green()<120);
    }
    void revisedProgressKeepsCurveAtTheBoundary() {
        SpeedGraph graph;graph.resize(396,100);graph.show();
        graph.updateData(sample(0));graph.updateData(sample(58));
        QTest::qWait(600);
        graph.updateData(sample(24)); // Inspect before another animation frame.
        const auto image=graph.grab().toImage();
        const int tip=qRound(graph.displayedFraction()*(image.width()-1));
        QVERIFY(blue(image.pixelColor(tip-2,40)));
    }
    void graphSpeedHasReservedHeader() {
        SpeedGraph graph;graph.resize(280,100);graph.show();
        auto data=sample(10);graph.updateData(data,150.0*1024*1024);
        auto *speed=graph.findChild<QLabel*>("transferSpeed");QVERIFY(speed);
        QCOMPARE(speed->parentWidget(),&graph);
        QCOMPARE(speed->text(),QString("Speed: 150 MB/s"));
        QCoreApplication::processEvents();
        QCOMPARE(speed->x(),8);QVERIFY(speed->y()>=2);QVERIFY(speed->geometry().bottom()<20);
        QVERIFY(speed->alignment().testFlag(Qt::AlignLeft));
        for(const QString &state:{"running","paused","error","completed"}) {
            data=sample(75);data["state"]=state=="running"?"running":(state=="paused"?"paused":"stopped");
            data["error"]=state=="error"?5:0;graph.updateData(data,150.0*1024*1024);
            if(state=="running")QTest::qWait(250);
            const auto image=graph.grab().toImage();
            QVERIFY(inkCoverage(speed->grab().toImage(),speed->palette().color(QPalette::WindowText))>5);
            // Inspect the plot independently of subpixel-colored glyph edges.
            // Every pixel of the uncovered header must remain the plain graph
            // background, so this also detects leaked grid/fill/boundary paint.
            speed->hide();const auto header=graph.grab().toImage();speed->show();
            const auto scale=header.devicePixelRatio();
            const auto background=WinixExplorer::Colors::color("winixcopy.graph",QPalette::Base);
            for(int y=qRound(2*scale);y<qRound(20*scale);++y)
                for(int x=qRound(2*scale);x<header.width()-qRound(2*scale);++x)
                    QCOMPARE(header.pixelColor(x,y),background);
            int curvePixels=0;
            for(int y=qRound(36*scale);y<image.height()-qRound(scale);++y)for(int x=qRound(2*scale);x<image.width()-qRound(2*scale);++x) {
                const auto color=image.pixelColor(x,y);
                if(blue(color)||green(color)||pauseColor(color)||color==QColor("#e74856"))++curvePixels;
            }
            QVERIFY(curvePixels>20);
            const QString expected=state=="running"?"Speed: 150 MB/s":(state=="paused"?"Speed: Paused":(state=="error"?"Speed: Stopped":"Speed: Finished"));
            QCOMPARE(speed->text(),expected);QCOMPARE(graph.speedText(),expected);
            if(const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");!dir.isEmpty()) {
                QDir().mkpath(dir);QVERIFY(graph.grab().save(dir+"/graph-header-"+state+".png"));
            }
        }
        graph.setCompact(true);QVERIFY(!speed->isVisible());QCOMPARE(graph.height(),12);
        graph.setCompact(false);QVERIFY(speed->isVisible());QCOMPARE(graph.height(),100);
    }
    void logToggleIsIndependentOfDetails(){
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);window.updateJob("first",sample());
        QVERIFY(QTest::qWaitForWindowExposed(&window));auto *card=window.cards["first"];
        auto *details=card->findChild<QAbstractButton*>("detailsButton");auto *button=card->findChild<QPushButton*>("showLogsButton");
        QVERIFY(details&&button);QVERIFY(button->parentWidget()!=details);QVERIFY(!card->findChild<QWidget*>("fileLogPanel"));
        QTest::mouseClick(button,Qt::LeftButton);auto *panel=card->findChild<QWidget*>("fileLogPanel");QVERIFY(panel&&panel->isVisible());
        QCOMPARE(button->mapTo(&window,button->rect().center()).y(),details->mapTo(&window,details->rect().center()).y());
        QTest::mouseClick(details,Qt::LeftButton);QTest::qWait(100);QVERIFY(button->isVisible());QVERIFY(button->isChecked());QVERIFY(panel->isVisible());
        QTest::mouseClick(button,Qt::LeftButton);QTest::qWait(100);QVERIFY(button->isVisible());QVERIFY(!panel->isVisible());QTRY_COMPARE(window.height(),168);
        QTest::mouseClick(button,Qt::LeftButton);QTest::qWait(100);QVERIFY(panel->isVisible());QVERIFY(!details->isChecked());
        window.updateJob("second",sample());QVERIFY(card->isAncestorOf(button));QVERIFY(button->isChecked());
        auto *second=window.cards["second"]->findChild<QPushButton*>("showLogsButton");QVERIFY(second&&second!=button);QVERIFY(!second->isChecked());
        window.removeJob("second");QVERIFY(button->isChecked());QVERIFY(panel->isVisible());
    }
    void movingWindowDoesNotPreventCompactFit() {
        ProgressWindow window([](auto,auto){},[](bool){});auto data=sample(58);data["state"]="paused";
        window.setIntegrationState(true,true);window.updateJob("fixture",data);
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(200);
        window.move(window.pos()+QPoint(50,50));QTest::qWait(100);
        auto *details=window.findChild<QAbstractButton*>("detailsButton");QVERIFY(details);
        QTest::mouseClick(details,Qt::LeftButton);QTRY_COMPARE(window.height(),168);QTest::qWait(200);QCOMPARE(window.height(),168);
        QTest::mouseClick(details,Qt::LeftButton);QTRY_COMPARE(window.height(),366);
        auto *logs=window.findChild<QPushButton*>("showLogsButton");QVERIFY(logs);
        QTest::mouseClick(logs,Qt::LeftButton);QTest::qWait(250);QVERIFY(window.logPresentation()["visible"].toBool());
        QTest::mouseClick(details,Qt::LeftButton);QTest::qWait(100);QVERIFY(logs->isChecked());
        QTest::mouseClick(logs,Qt::LeftButton);QTRY_COMPARE(window.height(),168);
    }
    void graphStartTouchesBorderAcrossResizes_data() {
        QTest::addColumn<double>("origin");QTest::addColumn<QString>("state");QTest::addColumn<bool>("useDark");
        for(double origin:{.0075,.08,.35})for(const QString &state:{"running","paused","error"})for(bool useDark:{true,false})
            QTest::newRow(qPrintable(QString("%1-%2-%3").arg(origin).arg(state).arg(useDark?"dark":"light")))<<origin<<state<<useDark;
    }
    void graphStartTouchesBorderAcrossResizes() {
        QFETCH(double,origin);QFETCH(QString,state);QFETCH(bool,useDark);
        const auto original=qApp->palette();
        struct RestorePalette {QPalette palette;~RestorePalette(){qApp->setPalette(palette);}} restore{original};
        auto palette=original;palette.setColor(QPalette::Window,useDark?QColor("#2b2b2b"):Qt::white);palette.setColor(QPalette::WindowText,useDark?Qt::white:Qt::black);qApp->setPalette(palette);setTestTheme(useDark);
        SpeedGraph graph;graph.resize(280,100);graph.show();
        auto data=sample(qRound(origin*100));data["processedBytes"]=data["totalBytes"].toDouble()*origin;
        graph.updateData(data,0,false);
        QVERIFY(!graph.hasMeasuredSpeed());
        const auto unknown=graph.grab().toImage();QVERIFY(!blue(unknown.pixelColor(2,75)));
        graph.updateData(data,55e6,true);
        QVERIFY(graph.hasMeasuredSpeed());QCOMPARE(graph.displayedSpeed(),55e6);
        // One observation must touch both the start and its confirmed endpoint.
        const auto single=graph.grab().toImage();
        bool startVisible=false;
        for(int y=qCeil(22*graph.devicePixelRatioF());y<single.height()-2;++y)startVisible|=blue(single.pixelColor(qCeil(graph.devicePixelRatioF()),y));
        QVERIFY(startVisible);
        data=sample(58);graph.updateData(data,90e6,true);QTest::qWait(400);
        if(state!="running") {data["state"]=state=="paused"?"paused":"stopped";data["error"]=state=="error"?5:0;graph.updateData(data,90e6,true);}
        const auto colored=[&](const QColor &color){return state=="paused"?pauseColor(color):(state=="error"?(color.red()>150&&color.green()<140):blue(color));};
        for(int width:{280,1400,560,280}) {
            graph.resize(width,100);QCoreApplication::processEvents();
            const auto image=graph.grab().toImage();const double dpr=graph.devicePixelRatioF();
            int first=-1,last=-1;
            for(int x=0;x<image.width();++x)for(int y=qCeil(22*dpr);y<image.height()-qCeil(dpr);++y)if(colored(image.pixelColor(x,y))){if(first<0)first=x;last=x;break;}
            QVERIFY2(first>=0&&first<=qCeil(dpr)+1,qPrintable(QString("left gap=%1 physical pixels at width=%2").arg(first).arg(width)));
            QVERIFY(std::abs(last-(.5+(width-1)*graph.displayedFraction())*dpr)<=3*dpr);
            QCOMPARE(graph.displayedSpeed(),graph.displayedLabelSpeed());
            if(const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");!dir.isEmpty()){
                QDir().mkpath(dir);QVERIFY(image.save(dir+QString("/border-%1-%2-%3-%4.png").arg(origin).arg(state).arg(useDark?"dark":"light").arg(width)));
            }
        }
    }
    void anchoredPathKeepsMeasuredSamplesAndProgressTip() {
        SpeedHistory history;history.append(.08,55);history.append(.2,150);history.append(.58,90);
        const auto measured=history.samples();const QRectF plot(.5,20.5,1399,79);
        const auto path=history.path(plot,150,true);
        QCOMPARE(path.elementAt(0).x,plot.left());
        QCOMPARE(path.elementAt(0).y,SpeedHistory::ordinate(55,150,plot));
        QCOMPARE(path.elementAt(path.elementCount()-1).x,plot.left()+plot.width()*.58);
        QCOMPARE(path.elementAt(3).x,plot.left()+plot.width()*.2);
        QCOMPARE(history.samples(),measured);
    }
    void graphAnchorSurvivesWindowStateChanges_data() {
        QTest::addColumn<bool>("useDark");QTest::newRow("dark")<<true;QTest::newRow("light")<<false;
    }
    void graphAnchorSurvivesWindowStateChanges() {
        QFETCH(bool,useDark);const auto original=qApp->palette();
        struct RestorePalette {QPalette palette;~RestorePalette(){qApp->setPalette(palette);}} restore{original};
        auto palette=original;palette.setColor(QPalette::Window,useDark?QColor("#2b2b2b"):Qt::white);palette.setColor(QPalette::WindowText,useDark?Qt::white:Qt::black);qApp->setPalette(palette);setTestTheme(useDark);
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        auto data=sample(8);data["state"]="paused";
        const auto check=[&](const QString &name){
            auto *graph=static_cast<SpeedGraph*>(window.findChild<QWidget*>("speedGraph"));QVERIFY(graph);
            const auto image=graph->grab().toImage();const auto dpr=graph->devicePixelRatioF();
            int first=-1;
            for(int x=0;x<image.width()&&first<0;++x)for(int y=qCeil(22*dpr);y<image.height()-qCeil(dpr);++y)if(pauseColor(image.pixelColor(x,y))){first=x;break;}
            QVERIFY2(first>=0&&first<=qCeil(dpr)+1,qPrintable(name+QString(": first pixel=%1").arg(first)));
            if(const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");!dir.isEmpty()){QDir().mkpath(dir);QVERIFY(window.grab().save(dir+QString("/cycle-%1-%2.png").arg(useDark?"dark":"light",name)));}
        };
        const auto start=[&](const QString &token){
            data=sample(8);data["state"]="paused";window.updateJob(token,data);
            auto *graph=static_cast<SpeedGraph*>(window.findChild<QWidget*>("speedGraph"));QVERIFY(graph);graph->updateData(data,55e6,true);
            data=sample(58);data["state"]="paused";window.updateJob(token,data);
        };
        start("first");QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(250);check("normal");
        QTest::mouseClick(window.findChild<QPushButton*>("showLogsButton"),Qt::LeftButton);
        auto *maximize=window.findChild<QAbstractButton*>("maximizeButton");QTest::mouseClick(maximize,Qt::LeftButton);QTRY_VERIFY(window.isMaximized());QTest::qWait(300);check("maximized");
        QTest::mouseClick(maximize,Qt::LeftButton);QTRY_VERIFY(!window.isMaximized());QTest::qWait(300);check("restored");
        window.hide();QVERIFY(!window.isVisible());window.reveal(false);QTest::qWait(200);check("reopened");
        window.removeJob("first");QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        start("second");QTest::qWait(200);check("new-operation");
        auto *details=window.findChild<QAbstractButton*>("detailsButton");QTest::mouseClick(details,Qt::LeftButton);QTest::qWait(200);
        QVERIFY(window.findChild<QPushButton*>("showLogsButton")->isVisible());
        if(const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");!dir.isEmpty())QVERIFY(window.grab().save(dir+QString("/cycle-%1-collapsed.png").arg(useDark?"dark":"light")));
        QTest::mouseClick(details,Qt::LeftButton);QTest::qWait(200);check("expanded-again");
    }
    void startupUnknownSpeedSeedsOnceWithoutFalseHistory() {
        SpeedGraph graph;graph.resize(396,100);graph.show();
        auto data=sample(2);graph.updateData(data,0,false);
        QVERIFY(!graph.hasMeasuredSpeed());
        QVERIFY(graph.speedText().contains("Measuring"));
        QCOMPARE(graph.displayedScale(),0.0);
        data=sample(10);graph.updateData(data,0,false);QTest::qWait(160);
        QVERIFY(graph.displayedFraction()>.02&&graph.displayedFraction()<.1);
        const double unmeasuredEdge=graph.displayedFraction()*graph.width();
        graph.updateData(sample(12),55e6,true);
        QVERIFY(graph.hasMeasuredSpeed());
        QCOMPARE(graph.displayedSpeed(),55e6);
        QCOMPARE(graph.displayedLabelSpeed(),55e6);
        QCOMPARE(graph.displayedScale(),55e6);
        QVERIFY(!graph.speedText().contains("Measuring"));
        QTest::qWait(100);
        const QImage image=graph.grab().toImage();
        // The first measured speed anchors the rendered start at the border;
        // unavailable startup readings still never become zero-speed samples.
        QVERIFY(unmeasuredEdge>2);
        QVERIFY(blue(image.pixelColor(2,image.height()-4)));
        graph.updateData(sample(20),115e6,true);
        QCOMPARE(graph.displayedSpeed(),55e6); // Subsequent targets never seed again.
        QTest::qWait(350);
        QVERIFY(graph.displayedSpeed()>55e6&&graph.displayedSpeed()<80e6);
        QCOMPARE(graph.displayedLabelSpeed(),graph.displayedSpeed());
        const QString folder=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");
        if(!folder.isEmpty()){QDir().mkpath(folder);graph.grab().save(folder+"/startup-seeded.png");}
    }
    void measuredZeroDoesNotReseedTheCurve() {
        SpeedGraph graph;graph.resize(396,100);graph.show();
        graph.updateData(sample(2),0,true);
        QVERIFY(graph.hasMeasuredSpeed());
        QVERIFY(!graph.speedText().contains("Measuring"));
        graph.updateData(sample(10),55e6,true);
        QCOMPARE(graph.displayedSpeed(),0.0);
        QTest::qWait(120);
        QVERIFY(graph.displayedSpeed()>0&&graph.displayedSpeed()<10e6);
        QCOMPARE(graph.displayedLabelSpeed(),graph.displayedSpeed());
    }
    void synchronizedSpeedAndMonotoneRetarget() {
        SpeedGraph graph;graph.resize(396,100);graph.show();
        auto data=sample(10);graph.updateData(data,55e6);
        data=sample(20);graph.updateData(data,115e6);
        QCOMPARE(graph.displayedSpeed(),55e6);
        QTest::qWait(350);
        QVERIFY(graph.displayedSpeed()>55e6&&graph.displayedSpeed()<80e6);
        QCOMPARE(graph.displayedLabelSpeed(),graph.displayedSpeed());
        QVERIFY(graph.displayedFraction()<=.2&&graph.displayedFraction()>.1);
        const double before=graph.displayedSpeed();
        graph.updateData(data,45e6);QCOMPARE(graph.displayedSpeed(),before);
        double previous=before;
        for(int frame=0;frame<20;++frame) {
            QTest::qWait(20);
            QVERIFY(graph.displayedSpeed()<=previous);
            QVERIFY(graph.displayedSpeed()>=45e6);
            QCOMPARE(graph.displayedLabelSpeed(),graph.displayedSpeed());
            previous=graph.displayedSpeed();
        }
        auto paused=data;paused["state"]="paused";graph.updateData(paused,45e6);
        const auto frozen=graph.displayedSpeed();QTest::qWait(100);
        QCOMPARE(graph.displayedSpeed(),frozen);
    }
    void peakNormalizationAndHistoryRescaling() {
        const QRectF plot(.5,.5,395,79);
        const double bottom=plot.bottom(), height=bottom-16;
        QCOMPARE(SpeedHistory::ordinate(0,150,plot),bottom);
        QCOMPARE(SpeedHistory::ordinate(150,150,plot),16.0);
        QVERIFY(std::abs(SpeedHistory::ordinate(100,150,plot)-(bottom-height*2/3))<1e-10);
        SpeedHistory history;
        history.append(.1,150);history.append(.2,100);
        const auto old=history.path(plot,150);
        QCOMPARE(old.elementAt(0).y,16.0);
        history.append(.3,200);
        const auto rescaled=history.path(plot,200);
        QCOMPARE(rescaled.elementAt(0).y,bottom-height*.75);
        QCOMPARE(rescaled.elementAt(rescaled.elementCount()-1).y,16.0);
        QCOMPARE(SpeedHistory::ordinate(100,200,plot),bottom-height*.5);
        QCOMPARE(SpeedHistory::ordinate(0,0,plot),bottom);
        QCOMPARE(SpeedHistory::ordinate(.25,.25,plot),16.0);
    }
    void scaleOnlyUsesDisplayedPeaks() {
        SpeedGraph graph;graph.resize(396,100);graph.show();
        auto data=sample(10);graph.updateData(data,150e6);
        QCOMPARE(graph.displayedScale(),150e6);
        data=sample(20);graph.updateData(data,400e6);
        QCOMPARE(graph.displayedScale(),150e6); // An unseen target isn't a recorded peak.
        for(int frame=0;frame<12;++frame) {
            QTest::qWait(20);
            QCOMPARE(graph.displayedScale(),graph.displayedSpeed());
            QCOMPARE(graph.displayedLabelSpeed(),graph.displayedSpeed());
            QCOMPARE(SpeedHistory::ordinate(graph.displayedSpeed(),graph.displayedScale(),QRectF(.5,.5,395,79)),16.0);
        }
        const double peak=graph.displayedScale();
        graph.updateData(data,100e6);
        for(int frame=0;frame<12;++frame) {
            QTest::qWait(20);
            QCOMPARE(graph.displayedScale(),peak);
            QVERIFY(graph.displayedSpeed()<=peak);
        }
    }
    void subpixelHistoryRetainsPeaksAndValleys() {
        SpeedHistory narrow;
        narrow.append(.5,80);narrow.append(.50001,150);narrow.append(.50002,20);
        for(int i=30;i<1000;++i)narrow.append(.5+i*.000001,100);
        QVERIFY(narrow.samples().contains(QPointF(.50001,150)));
        QVERIFY(narrow.samples().contains(QPointF(.50002,20)));
        QVERIFY(narrow.samples().size()<=4);
        SpeedHistory history;
        QVector<double> low(512,1e10),high(512,-1);
        for(int i=0;i<=20000;++i) {
            const double fraction=i/20000.0;
            const double speed=i%137==0?200:(i%113==0?0:100+70*std::sin(i*.17));
            const int bin=qMin(511,int(fraction*512));
            low[bin]=qMin(low[bin],speed);high[bin]=qMax(high[bin],speed);
            history.append(fraction,speed);
        }
        QVERIFY(history.samples().size()<=2048);
        QVector<double> savedLow(512,1e10),savedHigh(512,-1);
        double previous=-1;
        for(const auto &point:history.samples()) {
            QVERIFY(point.x()>=previous);previous=point.x();
            const int bin=qMin(511,int(point.x()*512));
            savedLow[bin]=qMin(savedLow[bin],point.y());savedHigh[bin]=qMax(savedHigh[bin],point.y());
        }
        QCOMPARE(savedLow,low);QCOMPARE(savedHigh,high);
        history.truncate(.4);
        for(const auto &point:history.samples())QVERIFY(point.x()<=.4);
    }
    void curveInterpolatesExtremaWithoutOvershoot() {
        SpeedHistory history;
        for(const auto &point:QVector<QPointF>{{0,0},{.1,150},{.2,100},{.201,20},{.202,110},{.5,200},{.6,0}})
            history.append(point.x(),point.y());
        const QRectF plot(.5,.5,395,79);
        const auto path=history.path(plot,200);
        QCOMPARE(path.elementCount(),1+3*(history.samples().size()-1));
        for(qsizetype i=1;i<history.samples().size();++i) {
            const double a=SpeedHistory::ordinate(history.samples()[i-1].y(),200,plot);
            const double b=SpeedHistory::ordinate(history.samples()[i].y(),200,plot);
            const int first=1+3*(i-1);
            for(int control=0;control<2;++control) {
                const auto element=path.elementAt(first+control);
                QVERIFY(element.y>=qMin(a,b)&&element.y<=qMax(a,b));
            }
            const auto end=path.elementAt(first+2);
            QCOMPARE(end.x,plot.left()+plot.width()*history.samples()[i].x());
            QCOMPARE(end.y,b);
        }
        SpeedHistory stalled;
        stalled.append(.1,150);stalled.append(.1,20);stalled.append(.1,80);stalled.append(.2,100);
        const auto stalledPath=stalled.path(plot,150);
        for(int i=0;i<stalledPath.elementCount();++i) {
            QVERIFY(std::isfinite(stalledPath.elementAt(i).y));
            QVERIFY(stalledPath.elementAt(i).y>=16&&stalledPath.elementAt(i).y<=plot.bottom());
        }
    }
    void monotoneDetailIsSmoothedWhileTurningPointsStayExact() {
        SpeedHistory history;
        history.append(0,0);
        for(int i=1;i<=100;++i)history.append(i*.001,i+.2*std::sin(i));
        history.append(.101,150);history.append(.102,20);history.append(.2,100);
        const QRectF plot(.5,.5,395,79);
        const auto path=history.path(plot,150);
        QVERIFY(path.elementCount()<30);
        bool peak=false,valley=false;
        for(int i=0;i<path.elementCount();++i) {
            const auto e=path.elementAt(i);
            if(e.type==QPainterPath::CurveToDataElement && (i+1==path.elementCount() || path.elementAt(i+1).type!=QPainterPath::CurveToDataElement)) {
                if(std::abs(e.x-(plot.left()+.101*plot.width()))<1e-9) {QCOMPARE(e.y,16.0);peak=true;}
                if(std::abs(e.x-(plot.left()+.102*plot.width()))<1e-9) {QCOMPARE(e.y,SpeedHistory::ordinate(20,150,plot));valley=true;}
            }
        }
        QVERIFY(peak&&valley);
    }
    void preciseProgressKeepsLabelsTogether() {
        ProgressWindow window([](auto,auto){},[](bool){});
        auto data=sample(23);data["processedBytes"]=data["totalBytes"].toDouble()*.237;
        window.updateJob("fixture",data);
        QCOMPARE(window.findChild<QLabel*>("percentage")->text(),QString("24% complete"));
        QVERIFY(window.windowTitle().startsWith("24% complete"));
        data=sample(99);data["processedBytes"]=data["totalBytes"].toDouble()*.999;
        window.updateJob("fixture",data);
        QTRY_COMPARE(window.findChild<QLabel*>("percentage")->text(),QString("99% complete"));
        QVERIFY(window.windowTitle().startsWith("99% complete"));
    }
    void percentageLabelsFollowTheAnimatedBoundary() {
        ProgressWindow window([](auto,auto){},[](bool){});
        window.updateJob("fixture",sample(10));
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *graph=static_cast<SpeedGraph*>(window.findChild<QWidget*>("speedGraph"));QVERIFY(graph);
        auto *ring=static_cast<ProgressRing*>(window.findChild<QWidget*>("progressRing"));QVERIFY(ring);
        window.updateJob("fixture",sample(90));
        for(int frame=0;frame<25;++frame) {
            QTest::qWait(20);
            const int percent=qMin(99,qRound(graph->displayedFraction()*100));
            QCOMPARE(window.findChild<QLabel*>("percentage")->text(),QString("%1% complete").arg(percent));
            QCOMPARE(ring->displayedPercent(),percent);
            QCOMPARE(ring->displayedFraction(),graph->displayedFraction());
            QVERIFY(window.windowTitle().startsWith(QString::number(percent)+"% complete"));
            QVERIFY(graph->displayedFraction()<=.9);
        }
        auto completed=sample(100);completed["state"]="stopped";window.updateJob("fixture",completed);
        QCOMPARE(graph->displayedFraction(),1.0);
        QCOMPARE(ring->displayedFraction(),1.0);QCOMPARE(ring->displayedPercent(),100);
        QCOMPARE(window.findChild<QLabel*>("percentage")->text(),QString("Completed"));
    }
    void circularProgressRendering_data() {
        QTest::addColumn<bool>("useDark");
        QTest::addColumn<QString>("state");
        for(bool useDark:{true,false})for(const QString &state:{"running","paused","error","preparing","completed"})
            QTest::newRow(qPrintable(QString(useDark?"dark-":"light-")+state))<<useDark<<state;
    }
    void circularProgressRendering() {
        QFETCH(bool,useDark);QFETCH(QString,state);
        const auto original=qApp->palette();
        struct RestorePalette {QPalette palette;~RestorePalette(){qApp->setPalette(palette);}} restore{original};
        auto palette=original;palette.setColor(QPalette::Window,useDark?QColor("#2b2b2b"):Qt::white);qApp->setPalette(palette);setTestTheme(useDark);
        ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);
        auto data=sample(state=="preparing"?0:67);
        if(state=="paused")data["state"]="paused";
        if(state=="error"||state=="completed")data["state"]="stopped";
        if(state=="error")data["error"]=5;
        if(state=="preparing")data["totalBytes"]=0;
        window.updateJob("fixture",data);window.reveal(false);QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *ring=static_cast<ProgressRing*>(window.findChild<QWidget*>("progressRing"));QVERIFY(ring);
        const auto pixels=ring->grab().toImage();const double scale=ring->devicePixelRatioF();
        const auto right=pixels.pixelColor(qRound(96*scale),qRound(50*scale));
        const auto left=pixels.pixelColor(qRound(4*scale),qRound(50*scale));
        const QColor track=useDark?QColor("#3b444c"):QColor::fromRgba(qApp->palette().color(QPalette::Mid).rgba());
        if(state=="preparing")QCOMPARE(right,track);
        else if(state=="paused") {if(useDark)QVERIFY(pauseColor(right));else QCOMPARE(right.rgba(),WinixExplorer::Colors::semantic("neutral",qApp->palette()).rgba());}
        else if(state=="error")QCOMPARE(right.rgba(),(useDark?QColor("#e74856"):WinixExplorer::Colors::semantic("negative",qApp->palette())).rgba());
        else if(state=="completed")QVERIFY(green(right));
        else QVERIFY(blue(right));
        if(state=="completed") {QVERIFY(green(left));QCOMPARE(ring->displayedPercent(),100);}
        else QCOMPARE(left,track);
        QVERIFY(ring->accessibleName().contains(QString::number(ring->displayedPercent())+"%"));
        if(state=="paused")QVERIFY(ring->accessibleName().contains("Paused"));
        if(state=="error")QVERIFY(ring->accessibleName().contains("Stopped"));
        if(state=="preparing")QVERIFY(ring->accessibleName().contains("Preparing"));
        if(const auto dir=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");!dir.isEmpty()) {
            QDir().mkpath(dir);QVERIFY(window.grab().save(dir+QString("/ring-%1-%2.png").arg(useDark?"dark":"light",state)));
        }
    }
    void pausedCollapseAndIdenticalReports() {
        ProgressWindow window([](auto,auto){},[](bool){});
        auto data=sample(76);data["state"]="paused";data["speed"]=0;
        window.setIntegrationState(true,true);window.updateJob("fixture",data);
        QVERIFY(QTest::qWaitForWindowExposed(&window));QTest::qWait(300);
        auto *graph=window.findChild<QWidget*>("speedGraph");QVERIFY(graph);
        PaintCounter paints;graph->installEventFilter(&paints);
        for(int i=0;i<8;++i){window.updateJob("fixture",data);QTest::qWait(40);}
        QVERIFY2(paints.count<=1,"Identical paused reports repeatedly repainted the graph");
        auto *details=window.findChild<QAbstractButton*>("detailsButton");QVERIFY(details);
        QTest::mouseClick(details,Qt::LeftButton);QTest::qWait(300);
        QCOMPARE(window.height(),168);
        for(int i=0;i<3;++i){data["percentage"]=76+i;window.updateJob("fixture",data);window.setIntegrationState(true,true);QTest::qWait(80);}
        QCOMPARE(window.height(),168);
        QCOMPARE(details->mapTo(&window,details->rect().bottomLeft()).y(),window.height()-2);
        const QString capture=qEnvironmentVariable("WINIXCOPY_CAPTURE_DIR");
        if(!capture.isEmpty()){QDir().mkpath(capture);QVERIFY(window.grab().save(capture+"/collapsed-wayland.png"));}
        QTest::mouseClick(details,Qt::LeftButton);QTest::qWait(300);
        QCOMPARE(window.height(),366);
        if(!capture.isEmpty())QVERIFY(window.grab().save(capture+"/expanded-wayland.png"));
    }
};
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    auto palette=app.palette();palette.setColor(QPalette::Window,QColor("#2b2b2b"));palette.setColor(QPalette::WindowText,Qt::white);app.setPalette(palette);
    configureWinixCopyFont();UiTests tests;return QTest::qExec(&tests,argc,argv);
}
#include "ui.moc"
