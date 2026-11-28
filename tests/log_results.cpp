// SPDX-License-Identifier: GPL-3.0-or-later
#include "operationlog.h"
#include "logview.h"
#include "joblog.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>
#include <future>

namespace {
QString source(int n) { return QString("file:///source/file-%1").arg(n); }
QString destination(int n) { return QString("file:///target/file-%1").arg(n); }
struct Database {
    QString name;
    QSqlDatabase db;
    explicit Database(const QString &path) {
        static int number=0;name=QString("result-test-%1").arg(++number);
        db=QSqlDatabase::addDatabase("QSQLITE",name);db.setDatabaseName(path);
        if(!db.open())qFatal("%s",qPrintable(db.lastError().text()));
    }
    ~Database() { db.close();db=QSqlDatabase();QSqlDatabase::removeDatabase(name); }
    QVariant value(const QString &sql) {
        QSqlQuery query(db);
        if(!query.exec(sql)||!query.next())qFatal("%s: %s",qPrintable(sql),qPrintable(query.lastError().text()));
        return query.value(0);
    }
};
}
class ResultTests : public QObject {
    Q_OBJECT
    QTemporaryDir m_directory;
private Q_SLOTS:
    void initTestCase() {
        QVERIFY(m_directory.isValid());
        qputenv("WINIXCOPY_LOG_DIRECTORY",m_directory.path().toUtf8());
        qputenv("XDG_CONFIG_HOME",(m_directory.path()+"/config").toUtf8());
        qunsetenv("WINIXEXPLORER_DESKTOP_CONFIG_HOME");
    }
    void init() {qputenv("WINIXCOPY_LOG_RECOVERY_DIRECTORY",(m_directory.path()+"/recovery-"+QString::fromLatin1(QTest::currentTestFunction())).toUtf8());}
    void outOfRangeNativeSizeRemainsUnknown() {
        JobLog log("Copy");log.update({{"state","stopped"},{"error",0},{"totalBytes",1e300}});
        QVERIFY2(log.error().isEmpty(),qPrintable(log.error()));
        Database db(log.path());QCOMPARE(db.value("SELECT size FROM results").toLongLong(),-1);
    }
    void inventoryAndProgressDoNotAllocateResultNumbers() {
        WinixCopyLog::Writer writer("Copy");QVERIFY2(writer.error().isEmpty(),qPrintable(writer.error()));
        writer.plan({{"version",1},{"engine","KIO"},{"sources",QJsonArray{source(0)}},{"resumeImplemented",false},{"verificationImplemented",false}});
        for(int i=0;i<1000;++i)writer.inventory(source(i),destination(i),"File",3,QString::number(i),{{"size","3"}});
        writer.begin(source(899),destination(899),"File",3,{},"899",{{"size","3"}});
        writer.item(source(899),destination(899),"File",3,"Paused",{},0,"899");
        writer.item(source(899),destination(899),"File",3,"Running",{},0,"899");
        QVERIFY(writer.flush());FileLogModel model;QVERIFY(model.open(writer.path()));
        QCOMPARE(model.itemCount(),1000);QCOMPARE(model.rowCount(),0);QVERIFY(model.resultLog());
        writer.result(source(899),destination(899),"File","Completed",{},0,"899");QVERIFY(writer.flush());QVERIFY(model.refresh());
        QCOMPARE(model.rowCount(),1);QCOMPARE(model.textFields(0)[0],QString("#0001"));
        writer.result(source(1),destination(1),"File","Skipped","Native conflict decision",0,"1");QVERIFY(writer.flush());QVERIFY(model.refresh());
        QCOMPARE(model.rowCount(),2);QCOMPARE(model.textFields(0)[0],QString("#0002"));QCOMPARE(model.textFields(1)[0],QString("#0001"));
        Database db(writer.path());QCOMPARE(db.value("SELECT item_id FROM results WHERE seq=1").toInt(),900);
        QCOMPARE(db.value("SELECT item_id FROM results WHERE seq=2").toInt(),2);
        QCOMPARE(db.value("SELECT COUNT(*) FROM attempts WHERE item_id=900").toInt(),1);
        QVERIFY(!db.value("SELECT operation_id FROM meta").toString().isEmpty());
        QCOMPARE(db.value("SELECT plan_version FROM meta").toInt(),1);
        const auto plan=QJsonDocument::fromJson(db.value("SELECT plan_json FROM meta").toByteArray()).object();
        QVERIFY(!plan["resumeImplemented"].toBool());QVERIFY(!plan["verificationImplemented"].toBool());
        writer.finish(1,"Native cancellation");QVERIFY2(writer.error().isEmpty(),qPrintable(writer.error()));
        QCOMPARE(db.value("SELECT result_count FROM meta").toInt(),3);
        QCOMPARE(db.value("SELECT COUNT(*) FROM results WHERE evidence_scope='operation' AND state='Cancelled'").toInt(),1);
        QCOMPARE(db.value("SELECT COUNT(*) FROM items WHERE state='Not processed'").toInt(),998);
    }
    void slowDurableCommitRemainsAliveWithoutEarlyAcknowledgement() {
        const auto arm=m_directory.filePath("slow-sync-arm");
        const auto oldPreload=qgetenv("LD_PRELOAD");
        qputenv("LD_PRELOAD",QByteArray(WINIXCOPY_TEST_SLOW_SYNC));
        qputenv("WINIXCOPY_TEST_SYNC_ARM",arm.toUtf8());
        WinixCopyLog::Writer writer("Copy");
        if(oldPreload.isNull())qunsetenv("LD_PRELOAD");else qputenv("LD_PRELOAD",oldPreload);
        qunsetenv("WINIXCOPY_TEST_SYNC_ARM");
        QVERIFY2(writer.error().isEmpty(),qPrintable(writer.error()));
        writer.item(source(0),destination(0),"File",1,"Completed");QVERIFY(writer.flush());
        Database db(writer.path());QCOMPARE(db.value("SELECT COUNT(*) FROM results").toInt(),1);
        QFile marker(arm);QVERIFY(marker.open(QIODevice::WriteOnly));marker.close();
        writer.item(source(1),destination(1),"File",1,"Completed");
        auto commit=std::async(std::launch::async,[&]{return writer.flush();});
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(arm+".entered"),3000);
        QTest::qWait(5500);
        QVERIFY2(writer.error().isEmpty(),qPrintable(writer.error()));
        QVERIFY(commit.wait_for(std::chrono::milliseconds(0))==std::future_status::timeout);
        QCOMPARE(db.value("SELECT COUNT(*) FROM results").toInt(),1);
        QTRY_VERIFY_WITH_TIMEOUT(commit.wait_for(std::chrono::milliseconds(0))==std::future_status::ready,5000);
        QVERIFY(commit.get());QCOMPARE(db.value("SELECT result_count FROM meta").toInt(),2);
        QCOMPARE(db.value("SELECT MIN(seq) FROM results").toInt(),1);
        QCOMPARE(db.value("SELECT MAX(seq) FROM results").toInt(),2);
        writer.finish(0,{});QVERIFY2(writer.error().isEmpty(),qPrintable(writer.error()));
        QFile::remove(arm);QFile::remove(arm+".entered");
    }
    void retriesKeepTheirOwnSnapshotsAndHistory() {
        WinixCopyLog::Writer writer("Copy");
        const QJsonObject before{{"size","3"},{"mtimeNanoseconds","1"}},after{{"size","3"},{"mtimeNanoseconds","2"}};
        writer.inventory(source(0),destination(0),"File",3,"same-item",before);
        writer.begin(source(0),destination(0),"File",3,{},"same-item",before);
        writer.result(source(0),destination(0),"File","Failed","Permission denied",13,"same-item");QVERIFY(writer.flush());
        writer.begin(source(0),destination(0),"File",3,{},"same-item",after);QVERIFY(writer.flush());
        FileLogModel model;QVERIFY(model.open(writer.path()));QCOMPARE(model.rowCount(),1);QCOMPARE(model.completedCount(),0);
        writer.result(source(0),destination(0),"File","Completed",{},0,"same-item");QVERIFY(writer.flush());
        writer.renameDestination(destination(0),"file:///renamed/file");QVERIFY(writer.flush());QVERIFY(model.refresh());
        QCOMPARE(model.rowCount(),2);QVERIFY(model.textLine(0).contains("COPY COMPLETED"));QVERIFY(model.textLine(1).contains("Permission denied"));
        Database db(writer.path());QCOMPARE(db.value("SELECT COUNT(*) FROM attempts").toInt(),2);
        QCOMPARE(db.value("SELECT number FROM attempts ORDER BY id DESC LIMIT 1").toInt(),2);
        QCOMPARE(db.value("SELECT source_revision FROM items").toInt(),2);
        QCOMPARE(QJsonDocument::fromJson(db.value("SELECT source_snapshot FROM attempts WHERE number=1").toByteArray()).object(),before);
        QCOMPARE(QJsonDocument::fromJson(db.value("SELECT source_snapshot FROM attempts WHERE number=2").toByteArray()).object(),after);
        QCOMPARE(db.value("SELECT destination FROM results WHERE seq=2").toString(),destination(0));
        QCOMPARE(db.value("SELECT destination FROM items").toString(),QString("file:///renamed/file"));
        QSqlQuery mutation(db.db);QVERIFY(!mutation.exec("UPDATE results SET state='Changed'"));QVERIFY(!mutation.exec("DELETE FROM results"));
        QVERIFY(mutation.exec("PRAGMA foreign_key_check"));QVERIFY(!mutation.next());
        writer.finish(0,{});
    }
    void repeatedAcknowledgementsDoNotCreateAttempts() {
        WinixCopyLog::Writer writer("Copy");writer.item(source(0),destination(0),"File",3,"Completed");
        writer.item(source(0),destination(0),"File",3,"Completed");writer.item(source(0),destination(0),"File",3,"Pending");QVERIFY(writer.flush());
        Database db(writer.path());QCOMPARE(db.value("SELECT result_count FROM meta").toInt(),1);QCOMPARE(db.value("SELECT COUNT(*) FROM attempts").toInt(),1);
        writer.item(source(0),destination(0),"File",3,"Running");writer.item(source(0),destination(0),"File",3,"Completed");QVERIFY(writer.flush());
        QCOMPARE(db.value("SELECT result_count FROM meta").toInt(),2);QCOMPARE(db.value("SELECT COUNT(*) FROM attempts").toInt(),2);
        writer.finish(0,{});
    }
    void subtreeHasOneAcknowledgementAndDirectoryHasAnHonestLabel() {
        WinixCopyLog::Writer copy("Copy");copy.item("file:///tree","file:///out","Directory",0,"Completed");QVERIFY(copy.flush());
        FileLogModel model;QVERIFY(model.open(copy.path()));QVERIFY(model.textLine(0).contains("[FOLDER READY]"));QVERIFY(!model.textLine(0).contains("COPY COMPLETED"));copy.finish(0,{});
        WinixCopyLog::Writer move("Move");move.item("file:///tree","file:///out","Directory",0);
        for(int i=0;i<100;++i)move.item(QString("file:///tree/%1").arg(i),QString("file:///out/%1").arg(i),"File",1);
        move.subtree("file:///tree","file:///renamed","Completed","Native atomic rename");move.finish(0,{});
        QVERIFY(model.open(move.path()));QCOMPARE(model.rowCount(),1);QCOMPARE(model.itemCount(),101);QCOMPARE(model.completedCount(),101);
        Database db(move.path());QCOMPARE(db.value("SELECT evidence_scope FROM results").toString(),QString("subtree"));
        QCOMPARE(db.value("SELECT COUNT(*) FROM attempts").toInt(),1);
    }
    void successfulJobDoesNotInventUnobservedFileSuccesses() {
        WinixCopyLog::Writer writer("Copy");for(int i=0;i<1000;++i)writer.item(source(i),destination(i),"File",1);
        writer.finish(0,{});FileLogModel model;QVERIFY(model.open(writer.path()));QVERIFY(model.hasWarning());
        QCOMPARE(model.rowCount(),1);QCOMPARE(model.completedCount(),0);QVERIFY(model.textLine(0).contains("UNCONFIRMED"));
        Database db(writer.path());QCOMPARE(db.value("SELECT COUNT(*) FROM items WHERE state='Unconfirmed'").toInt(),1000);
        QCOMPARE(db.value("SELECT COUNT(*) FROM results WHERE item_id IS NOT NULL").toInt(),0);
    }
    void subtreeDoesNotOverwriteEarlierIndividualEvidence() {
        WinixCopyLog::Writer writer("Copy");writer.item("file:///tree","file:///out","Directory",0,"Completed");
        writer.item("file:///tree/failed","file:///out/failed","File",1,"Failed","Native file error",13);
        writer.item("file:///tree/pending","file:///out/pending","File",1);
        writer.subtree("file:///tree",{},"Skipped","Native decision skipped remaining descendants");QVERIFY(writer.flush());
        Database db(writer.path());QCOMPARE(db.value("SELECT state FROM items WHERE source='file:///tree'").toString(),QString("Completed"));
        QCOMPARE(db.value("SELECT state FROM items WHERE source='file:///tree/failed'").toString(),QString("Failed"));
        QCOMPARE(db.value("SELECT state FROM items WHERE source='file:///tree/pending'").toString(),QString("Skipped"));
        QCOMPARE(db.value("SELECT COUNT(*) FROM results").toInt(),3);
        QCOMPARE(db.value("SELECT state FROM results WHERE seq=2").toString(),QString("Failed"));writer.finish(1,"Cancelled");
    }
    void skippedDirectoryResolvesItsOpenAttempt() {
        WinixCopyLog::Writer writer("Copy");
        writer.inventory("file:///tree","file:///out","Directory",0,"root",{});
        writer.begin("file:///tree","file:///out","Directory",0,{},"root",{});
        writer.item("file:///tree/done","file:///out/done","File",1,"Completed","Earlier native completion");
        writer.item("file:///tree/pending","file:///out/pending","File",1);
        writer.subtree("file:///tree",{},"Skipped","Native directory conflict policy");writer.finish(0,{});
        Database db(writer.path());
        QCOMPARE(db.value("SELECT state FROM items WHERE source='file:///tree'").toString(),QString("Skipped"));
        QCOMPARE(db.value("SELECT state FROM items WHERE source='file:///tree/done'").toString(),QString("Completed"));
        QCOMPARE(db.value("SELECT state FROM items WHERE source='file:///tree/pending'").toString(),QString("Skipped"));
        QCOMPARE(db.value("SELECT COUNT(*) FROM attempts WHERE state IN ('Running','Unconfirmed')").toInt(),0);
        QCOMPARE(db.value("SELECT complete FROM meta").toInt(),1);
    }
    void jobFailureWithoutItemCallbackRemainsUnconfirmed() {
        WinixCopyLog::Writer writer("Copy");writer.item(source(0),destination(0),"File",3,"Running");
        writer.item(source(1),destination(1),"File",3);writer.finish(17,"Native job failed without an individual result");
        Database db(writer.path());QCOMPARE(db.value("SELECT state FROM items WHERE id=1").toString(),QString("Unconfirmed"));
        QCOMPARE(db.value("SELECT state FROM items WHERE id=2").toString(),QString("Not processed"));
        QCOMPARE(db.value("SELECT state FROM attempts").toString(),QString("Unconfirmed"));
        QCOMPARE(db.value("SELECT COUNT(*) FROM results").toInt(),1);QCOMPARE(db.value("SELECT state FROM results").toString(),QString("Failed"));
        QCOMPARE(db.value("SELECT evidence_scope FROM results").toString(),QString("operation"));QCOMPARE(db.value("SELECT complete FROM meta").toInt(),0);
    }
    void confirmedFileErrorRemainsVisibleWithNominalJobSuccess() {
        WinixCopyLog::Writer writer("Copy");writer.item(source(0),destination(0),"File",1,"Failed","Native file failure",13);writer.finish(0,{});
        FileLogModel model;QVERIFY(model.open(writer.path()));QVERIFY(model.hasWarning());QVERIFY(model.status().contains("1 failed items"));QCOMPARE(model.rowCount(),1);
        Database db(writer.path());QCOMPARE(db.value("SELECT failed FROM meta").toInt(),1);
    }
    void pagesStayPinnedUntilRefresh() {
        WinixCopyLog::Writer writer("Copy");for(int i=0;i<300;++i)writer.item(source(i),destination(i),"File",1,"Completed");QVERIFY(writer.flush());
        FileLogModel model;QVERIFY(model.open(writer.path()));QCOMPARE(model.data(model.index(0,FileLogModel::Number)).toInt(),300);
        for(int i=300;i<330;++i)writer.item(source(i),destination(i),"File",1,"Completed");QVERIFY(writer.flush());
        QCOMPARE(model.data(model.index(128,FileLogModel::Number)).toInt(),172);QCOMPARE(model.data(model.index(299,FileLogModel::Number)).toInt(),1);
        QVERIFY(model.refresh());QCOMPARE(model.data(model.index(0,FileLogModel::Number)).toInt(),330);QVERIFY(model.cachedRows()<=512);writer.finish(0,{});
    }
    void badEventIsIsolatedAndReplayedWithoutDuplicateResults() {
        WinixCopyLog::Writer writer("Copy");writer.item(source(0),destination(0),"File",1,"Completed");QVERIFY(writer.flush());
        Database db(writer.path());QSqlQuery injected(db.db);
        QVERIFY(injected.exec("CREATE TRIGGER injected_failure BEFORE INSERT ON results WHEN NEW.name='file-2' BEGIN SELECT RAISE(ABORT,'injected result failure'); END"));
        writer.item(source(1),destination(1),"File",1,"Completed");writer.item(source(2),destination(2),"File",1,"Completed");
        QVERIFY(!writer.flush());QVERIFY(writer.error().contains("injected result failure"));
        QCOMPARE(db.value("SELECT result_count FROM meta").toInt(),2);
        QCOMPARE(db.value("SELECT COUNT(*) FROM items").toInt(),2);QCOMPARE(db.value("SELECT COUNT(*) FROM attempts").toInt(),2);
        QCOMPARE(db.value("SELECT COUNT(*) FROM delivery_receipts WHERE applied=0 AND result_event=1").toInt(),1);
        QVERIFY(injected.exec("DROP TRIGGER injected_failure"));
        QTRY_COMPARE_WITH_TIMEOUT(db.value("SELECT result_count FROM meta").toInt(),3,7000);
        QTRY_VERIFY_WITH_TIMEOUT(writer.error().isEmpty(),7000);
        QVERIFY(writer.flush());writer.finish(0,{});
        QCOMPARE(db.value("SELECT MIN(seq) FROM results").toInt(),1);QCOMPARE(db.value("SELECT MAX(seq) FROM results").toInt(),3);
        QCOMPARE(db.value("SELECT COUNT(*) FROM attempts").toInt(),3);
        QCOMPARE(db.value("SELECT complete FROM meta").toInt(),1);QCOMPARE(db.value("PRAGMA integrity_check").toString(),QString("ok"));
    }
};
QTEST_GUILESS_MAIN(ResultTests)
#include "log_results.moc"
