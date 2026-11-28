// SPDX-License-Identifier: GPL-3.0-or-later
#include "graphmotion.h"
#include <QTest>
#include <QVector>

class MotionTests : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void batchedProgressHasLessVelocityRipple() {
        double before = 0, after = 0, velocity = 0;
        double oldMin = 1, oldMax = 0, newMin = 1, newMax = 0;
        double oldLag = 0, newLag = 0;
        int measured = 0;
        for (int i = 1; i <= 1200; ++i) {
            const double target = ((i - 1) / 12) * .002; // 200 ms reports, 60 Hz frames.
            const double previousBefore = before, previousAfter = after;
            before += (target - before) * -std::expm1(-1.0 / 60 / .12);
            GraphMotion::advance(after, velocity, target, 1.0 / 60, 12);
            QVERIFY(after >= previousAfter && after <= target);
            if (i <= 300) continue;
            const double oldStep = (before - previousBefore) * 60, newStep = (after - previousAfter) * 60;
            oldMin = std::min(oldMin, oldStep); oldMax = std::max(oldMax, oldStep);
            newMin = std::min(newMin, newStep); newMax = std::max(newMax, newStep);
            oldLag += target - before; newLag += target - after; ++measured;
        }
        QVERIFY(newMax - newMin < .5 * (oldMax - oldMin));
        // At 1%/s, the extra average presentation delay stays below 100 ms.
        QVERIFY((newLag - oldLag) / measured < .001);
    }
    void smallSpeedFluctuationsAreQuieterWithoutBias() {
        double before = 100, after = 100, oldVelocity = 0, newVelocity = 0;
        double oldMin = 200, oldMax = 0, newMin = 200, newMax = 0, sum = 0;
        int measured = 0;
        for (int i = 0; i < 1800; ++i) {
            const double target = 100 + ((i / 30) % 2 ? 4 : -4);
            GraphMotion::advance(before, oldVelocity, target, 1.0 / 60, 2);
            GraphMotion::advance(after, newVelocity, target, 1.0 / 60, GraphMotion::speedResponse(after, target));
            if (i <= 300) continue;
            oldMin = std::min(oldMin, before); oldMax = std::max(oldMax, before);
            newMin = std::min(newMin, after); newMax = std::max(newMax, after);
            sum += after; ++measured;
        }
        QVERIFY(newMax - newMin < .8 * (oldMax - oldMin));
        QVERIFY(std::abs(sum / measured - 100) < .2);
    }
    void sustainedSpeedChangesConvergeWithoutOvershoot() {
        double value = 55, velocity = 0;
        for (const double target : {115.0, 5.0, 150.0, 0.0}) {
            for (int frame = 0; frame < 360; ++frame) {
                const double previous = value;
                GraphMotion::advance(value, velocity, target, 1.0 / 60, GraphMotion::speedResponse(value, target));
                QVERIFY(value >= std::min(previous, target) && value <= std::max(previous, target));
            }
            QVERIFY(std::abs(value - target) < .2);
        }
    }
    void reversingTargetsAndRevisedProgressAreBounded() {
        double value = 100, velocity = 200;
        GraphMotion::advance(value, velocity, 60, .016, 2);
        QVERIFY(value < 100 && value >= 60);
        GraphMotion::advance(value, velocity, 130, .016, 2);
        QVERIFY(value >= 60 && value <= 130);
        value = .4; velocity = .2;
        for (int i = 0; i < 120; ++i) {
            GraphMotion::advance(value, velocity, .41, 1.0 / 60, 12);
            QVERIFY(value >= .4 && value <= .41);
        }
        value = .2; velocity = 0; // An explicitly revised confirmed fraction.
        GraphMotion::advance(value, velocity, .21, .016, 12);
        QVERIFY(value >= .2 && value <= .21);
    }
    void irregularFramesStayFiniteAndBounded() {
        double value = 0, velocity = 0;
        for (int i = 0; i < 500; ++i) {
            const double dt = QVector<double>{.001,.008,.016,.033,.1}[i % 5];
            GraphMotion::advance(value, velocity, 1, dt, 12);
            QVERIFY(std::isfinite(value) && std::isfinite(velocity));
            QVERIFY(value >= 0 && value <= 1);
        }
        QVERIFY(value > .9999);
    }
};
QTEST_GUILESS_MAIN(MotionTests)
#include "motion.moc"
