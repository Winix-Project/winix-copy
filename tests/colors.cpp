// SPDX-License-Identifier: GPL-3.0-or-later
#include "colors.h"
#include "window.h"
#include "logview.h"
#include <KColorScheme>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QApplication>
using namespace WinixExplorer;
class CopyColorsTest:public QObject{
 Q_OBJECT
 QTemporaryDir temporary;
 QJsonObject sample(const QString &state){return {{"summary","Copying"},{"state",state},{"percentage",58},{"totalBytes",1000000},{"processedBytes",580000},{"speed",120000},{"value1","/tmp/sample.txt"},{"value2","/tmp/target/sample.txt"},{"suspendable",true},{"killable",true}};}
private Q_SLOTS:
 void initTestCase(){
  QVERIFY(temporary.isValid());
  if(qEnvironmentVariableIsEmpty("WINIX_COLOR_SHOTS")) qputenv("WINIX_COLOR_SHOTS",QFile::encodeName(temporary.filePath("screenshots")));
  QVERIFY(QDir().mkpath(qEnvironmentVariable("WINIX_COLOR_SHOTS")));
  qputenv("WINIX_COLOR_CONFIG",QFile::encodeName(temporary.filePath("appearance")));
  qputenv("WINIXCOPY_LOG_DIRECTORY",QFile::encodeName(temporary.filePath("logs")));
  Colors::initialize();configureWinixCopyFont();
 }
 void modesAndStates(){
  ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);window.reveal(false);
  FileLogModel model;LogTextView log(&model);log.resize(700,240);log.show();
  const QString out=qEnvironmentVariable("WINIX_COLOR_SHOTS");QDir().mkpath(out);
  for(const QString &mode:{QString("Dark"),QString("System"),QString("Dark")}){
   QVERIFY(Colors::saveMode(mode));QCoreApplication::processEvents();
   QCOMPARE(window.palette().color(QPalette::Window),mode=="Dark"?QColor("#2b2b2b"):qApp->palette().color(QPalette::Window));
   QCOMPARE(log.palette().color(QPalette::WindowText),mode=="Dark"?QColor("#ffffff"):qApp->palette().color(QPalette::Text));
   for(const QString &state:{QString("running"),QString("paused"),QString("error"),QString("success")}){
    auto data=sample(state=="error"||state=="success"?"stopped":state);
    if(state=="error"){data["error"]=5;data["body"]="The destination is not writable.";}
    if(state=="success"){data["percentage"]=100;data["processedBytes"]=1000000;}
    window.updateJob("sample",data);QTest::qWait(60);
    for(auto *label:window.findChildren<QLabel*>())if(label->isVisible()&&!label->text().isEmpty()){
     const bool error=label->text()=="The destination is not writable.";
     const QColor expected=error?(mode=="Dark"?QColor("#f28b82"):Colors::semantic("negative",qApp->palette())):
       (mode=="Dark"?QColor("#ffffff"):qApp->palette().color(QPalette::WindowText));
     QCOMPARE(label->palette().color(QPalette::WindowText),expected);
    }
    QVERIFY(window.grab().save(out+"/copy-"+mode+"-"+state+".png"));
   }
   QVERIFY(log.grab().save(out+"/copy-log-"+mode+".png"));
  }
 }
 void systemFollowsCustomPalette(){
  QVERIFY(Colors::saveMode("System"));
  auto config=KSharedConfig::openConfig(QDir(qEnvironmentVariable("XDG_CONFIG_HOME")).filePath("kdeglobals"));
  KConfigGroup(config,"Colors:Window").writeEntry("BackgroundNormal",QColor("#f1efdd"));
  KConfigGroup(config,"Colors:Window").writeEntry("ForegroundNormal",QColor("#15253b"));QVERIFY(config->sync());
  // Deliver a native palette change directly; changing the real desktop's
  // kdeglobals is neither necessary nor safe for this component test.
  qApp->setPalette(KColorScheme::createApplicationPalette(config));
  QTRY_COMPARE(qApp->palette().color(QPalette::Window),QColor("#f1efdd"));
  ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);window.updateJob("sample",sample("running"));window.reveal(false);QTest::qWait(40);
  QCOMPARE(window.palette().color(QPalette::Window),QColor("#f1efdd"));
  for(auto *label:window.findChildren<QLabel*>())if(label->isVisible())QCOMPARE(label->palette().color(QPalette::WindowText),QColor("#15253b"));
  QVERIFY(window.grab().save(qEnvironmentVariable("WINIX_COLOR_SHOTS")+"/copy-System-custom.png"));
 }
 void systemCloseHoverUsesNativeText(){
  QVERIFY(Colors::saveMode("System"));
  auto config=KSharedConfig::openConfig(QDir(qEnvironmentVariable("XDG_CONFIG_HOME")).filePath("kdeglobals"));
  KConfigGroup(config,"Colors:Selection").writeEntry("BackgroundNormal",QColor("#fedc78"));
  KConfigGroup(config,"Colors:Selection").writeEntry("ForegroundNormal",QColor("#132435"));QVERIFY(config->sync());
  qApp->setPalette(KColorScheme::createApplicationPalette(config));
  QTRY_COMPARE(qApp->palette().color(QPalette::HighlightedText),QColor("#132435"));
  ProgressWindow window([](auto,auto){},[](bool){});window.setIntegrationState(true,true);window.reveal(false);QTest::qWait(40);
  auto *close=window.findChild<QWidget*>("closeButton");QVERIFY(close);
  close->setAttribute(Qt::WA_UnderMouse,true);
  const auto image=close->grab().toImage();
  QVERIFY(image.save(qEnvironmentVariable("WINIX_COLOR_SHOTS")+"/copy-System-close-hover.png"));
  QCOMPARE(image.pixelColor(3,3).rgba(),qApp->palette().color(QPalette::Highlight).rgba());
  int darkInk=0;
  for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x){
   const auto pixel=image.pixelColor(x,y);if(pixel.red()<230&&pixel.green()<210&&pixel.blue()<120)++darkInk;
  }
  QVERIFY(darkInk>5);
 }
};
int main(int argc,char **argv){
 const auto display=qEnvironmentVariable("WAYLAND_DISPLAY");
 if(!display.isEmpty()&&!QDir::isAbsolutePath(display))
  qputenv("WAYLAND_DISPLAY",QFile::encodeName(QDir(qEnvironmentVariable("XDG_RUNTIME_DIR")).filePath(display)));
 QTemporaryDir profile;if(!profile.isValid())return 1;
 for(const QByteArray &kind:{QByteArray("CONFIG"),QByteArray("DATA"),QByteArray("CACHE"),QByteArray("STATE"),QByteArray("RUNTIME")}){
  const auto folder=profile.path()+"/"+QString::fromLatin1(kind).toLower();
  if(!QDir().mkpath(folder))return 1;
  QFile::setPermissions(folder,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner);
  qputenv("XDG_"+kind+(kind=="RUNTIME"?"_DIR":"_HOME"),folder.toUtf8());
 }
 // Use a complete native palette fixture. The shared runtime resolves a
 // named scheme when Colors:View is absent, which would bypass partial edits.
 if(!QFile::copy(QStringLiteral("/usr/share/color-schemes/BreezeLight.colors"),profile.path()+"/config/kdeglobals"))return 1;
 qunsetenv("WINIXEXPLORER_DESKTOP_CONFIG_HOME");qunsetenv("WINIXEXPLORER_DESKTOP_STATE_HOME");
 QApplication app(argc,argv);CopyColorsTest tests;return QTest::qExec(&tests,argc,argv);
}
#include "colors.moc"
