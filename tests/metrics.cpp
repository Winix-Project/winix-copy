// SPDX-License-Identifier: GPL-3.0-or-later
#include "transfermetrics.h"
#include <QTest>
#include <cmath>

namespace {
constexpr double mb=1024*1024;
QJsonObject snapshot(double bytes,QString state="running") {
    return {{"state",state},{"processedBytes",bytes},{"totalBytes",100000*mb},{"speed",0}};
}
struct Transfer {
    TransferMetrics metrics;
    double now=0,bytes=0;
    Transfer() { metrics.observe(snapshot(0),0); }
    void run(double rate,int seconds) {
        for(int i=0;i<seconds;++i){++now;bytes+=rate*mb;metrics.observe(snapshot(bytes),now);}
    }
};
}
class MetricsTests : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void startupReadingLeavesEstimatorIntervalsIntact() {
        TransferMetrics metrics;
        metrics.observe(snapshot(0),0);
        QVERIFY(!metrics.presentationSpeed());
        metrics.observe(snapshot(5.5*mb),.1);
        QVERIFY(!metrics.presentationSpeed());
        metrics.observe(snapshot(11*mb),.2);
        QCOMPARE(*metrics.presentationSpeed(),55*mb);
        QCOMPARE(metrics.graphSpeed(),0.0);
        QCOMPARE(metrics.estimateSpeed(),0.0);
        QVERIFY(!metrics.remainingSeconds());
        // A duplicate and a changing short rate do not retarget the held seed.
        metrics.observe(snapshot(11*mb),.2);
        metrics.observe(snapshot(45*mb),.8);
        QCOMPARE(*metrics.presentationSpeed(),55*mb);
        metrics.observe(snapshot(60*mb),1);
        // The regular rate still covers the full original 0..1 s interval.
        QCOMPARE(metrics.graphSpeed(),60*mb);
        QCOMPARE(metrics.estimateSpeed(),60*mb);
        QCOMPARE(*metrics.presentationSpeed(),metrics.graphSpeed());
        metrics.observe(snapshot(80*mb),2);
        const double expected=60*mb+(20*mb-60*mb)*-std::expm1(-1/1.4);
        QVERIFY(std::abs(metrics.graphSpeed()-expected)<1e-6);
        QCOMPARE(*metrics.presentationSpeed(),metrics.graphSpeed());
    }
    void startupPreparationPauseAndReset() {
        TransferMetrics metrics;
        metrics.observe(snapshot(50*mb),0);
        metrics.observe(snapshot(50*mb),10);
        QVERIFY(!metrics.presentationSpeed());
        metrics.observe(snapshot(61*mb),10.25);
        QVERIFY(std::abs(*metrics.presentationSpeed()-44*mb)<1e-6);
        QCOMPARE(metrics.graphSpeed(),0.0);
        metrics.observe(snapshot(61*mb,"paused"),10.3);
        metrics.advance(100);
        QVERIFY(!metrics.remainingSeconds());
        metrics.observe(snapshot(61*mb),100);
        metrics.observe(snapshot(105*mb),101);
        QCOMPARE(metrics.graphSpeed(),44*mb);
        metrics.observe(snapshot(0),102);
        QVERIFY(!metrics.presentationSpeed());
        metrics.observe(snapshot(4*mb),102.25);
        QCOMPARE(*metrics.presentationSpeed(),16*mb);
        QCOMPARE(metrics.graphSpeed(),0.0);
    }
    void startupPreparationWithSuppressedDuplicateReports() {
        TransferMetrics metrics;metrics.observe(snapshot(50*mb),0);
        // Identical bridge snapshots need not reach observe() during preparation.
        metrics.advance(10);
        QVERIFY(!metrics.presentationSpeed());
        metrics.observe(snapshot(61*mb),10.25);
        QCOMPARE(*metrics.presentationSpeed(),44*mb);
        QCOMPARE(metrics.graphSpeed(),0.0);
        QVERIFY(!metrics.remainingSeconds());
    }
    void startupSeedYieldsToStallBeforeFirstFullRate() {
        TransferMetrics metrics;metrics.observe(snapshot(0),0);
        metrics.observe(snapshot(11*mb),.25);
        QCOMPARE(*metrics.presentationSpeed(),44*mb);
        metrics.observe(snapshot(11*mb,"paused"),.3);
        metrics.observe(snapshot(11*mb),100);
        metrics.advance(106);
        QVERIFY(metrics.stalled());
        QVERIFY(metrics.presentationSpeed());
        QCOMPARE(*metrics.presentationSpeed(),0.0);
        QVERIFY(!metrics.remainingSeconds());
        metrics.observe(snapshot(55*mb),107);
        QCOMPARE(*metrics.presentationSpeed(),44*mb);
    }
    void measuredZeroRemainsAvailableAfterStartup() {
        TransferMetrics metrics;metrics.observe(snapshot(0),0);
        metrics.observe(snapshot(10*mb),1);
        QVERIFY(metrics.presentationSpeed());
        for(int now=2;now<=50;++now)metrics.observe(snapshot(10*mb),now);
        QVERIFY(metrics.stalled());
        QVERIFY(metrics.presentationSpeed());
        QCOMPARE(*metrics.presentationSpeed(),metrics.graphSpeed());
        QVERIFY(*metrics.presentationSpeed()<1);
    }
    void warmupAndShortBursts() {
        Transfer t;t.run(55,4);QVERIFY(!t.metrics.remainingSeconds());
        t.run(55,26);QVERIFY(t.metrics.remainingSeconds());
        t.run(115,3);
        QVERIFY(t.metrics.graphSpeed()<75*mb);
        QVERIFY(t.metrics.estimateSpeed()>50*mb&&t.metrics.estimateSpeed()<60*mb);
        t.run(55,10);QVERIFY(std::abs(t.metrics.graphSpeed()/mb-55)<1);
        t.run(220,1);QVERIFY(t.metrics.graphSpeed()<85*mb);
        QVERIFY(t.metrics.estimateSpeed()<62*mb);
    }
    void briefSlowdownAndPersistentChanges() {
        Transfer t;t.run(55,30);t.run(1,3);
        QVERIFY(t.metrics.estimateSpeed()>50*mb);
        t.run(55,15);t.run(5,20);
        QVERIFY(t.metrics.graphSpeed()<6*mb);
        QVERIFY(t.metrics.estimateSpeed()<15*mb);
        t.run(115,25);
        QVERIFY(t.metrics.graphSpeed()>110*mb);
        QVERIFY(t.metrics.estimateSpeed()>100*mb);
    }
    void actualTimeAndReportCadence() {
        Transfer slow;slow.run(55,30);
        TransferMetrics frequent;frequent.observe(snapshot(0),0);
        for(int tick=1;tick<=150;++tick) {
            const double time=tick/5.0;
            frequent.observe(snapshot(55*mb*time),time);
            frequent.observe(snapshot(55*mb*time),time); // Identical report isn't extra elapsed time.
        }
        QVERIFY(std::abs(frequent.estimateSpeed()-slow.metrics.estimateSpeed())<.001*mb);
        QVERIFY(std::abs(*frequent.remainingSeconds()-*slow.metrics.remainingSeconds())<.1);
    }
    void initialBurstThenSlowerStorage() {
        Transfer t;t.run(180,5);t.run(110,4);t.run(70,4);t.run(40,4);t.run(20,10);
        QVERIFY(t.metrics.estimateSpeed()<40*mb);
        QVERIFY(t.metrics.graphSpeed()<25*mb);
    }
    void preparationIsNotMeasuredTransferHistory() {
        Transfer t;t.metrics.advance(10);t.now=10;
        QVERIFY(!t.metrics.remainingSeconds());
        t.run(55,4);QVERIFY(!t.metrics.remainingSeconds());
        t.run(55,1);QVERIFY(t.metrics.remainingSeconds());
        QVERIFY(std::abs(t.metrics.estimateSpeed()/mb-55)<1);
    }
    void pauseStallAndRestart() {
        Transfer t;t.run(55,20);
        t.metrics.observe(snapshot(t.bytes,"paused"),t.now);
        t.metrics.advance(100);QVERIFY(!t.metrics.remainingSeconds());
        t.now=100;t.metrics.observe(snapshot(t.bytes),t.now);t.run(55,2);
        QVERIFY(!t.metrics.stalled());QVERIFY(t.metrics.remainingSeconds());
        QVERIFY(std::abs(t.metrics.estimateSpeed()/mb-55)<1);
        t.now+=6;t.metrics.advance(t.now);
        QVERIFY(t.metrics.stalled());QVERIFY(!t.metrics.remainingSeconds());
        t.run(55,1);QVERIFY(!t.metrics.stalled());QVERIFY(t.metrics.remainingSeconds());
        t.metrics.observe(snapshot(0),++t.now);
        QVERIFY(!t.metrics.remainingSeconds());
    }
};
QTEST_GUILESS_MAIN(MetricsTests)
#include "metrics.moc"
