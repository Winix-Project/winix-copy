#include "colors.h"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "window.h"
#include "graphmotion.h"
#include "logview.h"
#include "logsettings.h"
#include "logscrollbarstyle.h"
#include <KWindowSystem>
#include <QJsonArray>
#include <QScrollArea>
#include <QScrollBar>
#include <QKeyEvent>
#include <QPushButton>
#include <QSettings>
#include <QSizeGrip>
#include <QResizeEvent>
#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLinearGradient>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTimer>
#include <QTextLayout>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>
#include <algorithm>
#include <cmath>

#include "window_p.h"

using namespace WinixCopyUi;

ProgressRing::ProgressRing(QWidget *parent) : QWidget(parent) {
    setObjectName("progressRing");
    setFixedSize(100,100);
}
void ProgressRing::setProgress(double fraction,int percentage,const QJsonObject &data,const QString &status) {
    const bool paused=data["state"].toString()=="paused", error=data["error"].toInt()!=0;
    const bool completed=completedSuccessfully(data);
    if(m_fraction==fraction&&m_percentage==percentage&&m_paused==paused&&m_error==error&&m_completed==completed&&m_status==status)return;
    m_fraction=fraction;m_percentage=percentage;m_paused=paused;m_error=error;m_completed=completed;m_status=status;
    setAccessibleName(tr("%1% — %2").arg(percentage).arg(status));
    setToolTip(accessibleName());
    update();
}
void ProgressRing::paintEvent(QPaintEvent *) {
    QPainter painter(this);painter.setRenderHint(QPainter::Antialiasing);
    const QRectF circle(4,4,92,92);
    painter.setPen(QPen(tone("winixcopy.ringTrack",QPalette::Mid),6));
    painter.drawEllipse(circle);
    const QBrush ink=m_error?QBrush(stateTone("winixcopy.error","negative")):(m_paused?QBrush(stateTone("winixcopy.paused","neutral")):
        (m_completed?QBrush(progressGreen()):QBrush(progressBlueGradient(circle))));
    painter.setPen(QPen(ink,6,Qt::SolidLine,Qt::RoundCap));
    if(m_fraction>=1)painter.drawEllipse(circle);
    else if(m_fraction>0)painter.drawArc(circle,90*16,-qRound(360*16*m_fraction));
    painter.setPen(textColor());
    QFont number=font();number.setPixelSize(26);painter.setFont(number);
    painter.drawText(QRectF(8,30,84,33),Qt::AlignCenter,tr("%1%").arg(m_percentage));
    QFont status=font();status.setPixelSize(11);painter.setFont(status);
    painter.drawText(QRectF(8,62,84,17),Qt::AlignCenter,m_status);
}

SpeedGraph::SpeedGraph(QWidget *parent) : QWidget(parent) {
    setObjectName("speedGraph"); setFixedHeight(graphHeight); setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    auto *layout=new QVBoxLayout(this);layout->setContentsMargins(8,2,8,0);layout->setSpacing(0);
    m_speedLabel=new ElidedLabel;m_speedLabel->setObjectName("transferSpeed");m_speedLabel->setTextFormat(Qt::PlainText);
    m_speedLabel->setFixedHeight(16);m_speedLabel->setAlignment(Qt::AlignVCenter|Qt::AlignLeft);
    m_speedLabel->setAccessibleName(tr("Transfer speed"));layout->addWidget(m_speedLabel);layout->addStretch();
    m_clock.start();
    m_animation.setInterval(16);
    m_animation.setTimerType(Qt::PreciseTimer);
    connect(&m_animation,&QTimer::timeout,this,&SpeedGraph::animate);
}
void SpeedGraph::setCompact(bool compact) { m_compact=compact; m_speedLabel->setVisible(!compact); setFixedHeight(compact?12:graphHeight); update(); }
QString SpeedGraph::speedText() const { return m_speedLabel->text(); }
void SpeedGraph::refreshSpeedLabel() {
    const QString state=m_data["state"].toString();
    const QString value=state=="paused"?tr("Paused"):(state=="stopped"?(m_data["error"].toInt()?tr("Stopped"):tr("Finished")):
        (m_speedInitialized?tr("%1/s").arg(bytes(m_speed)):tr("Measuring…")));
    const QString text=tr("Speed: %1").arg(value);
    if(m_speedLabel->text()!=text) {m_speedLabel->setText(text);m_speedLabel->setToolTip(text);}
}
void SpeedGraph::updateData(const QJsonObject &data, double filteredSpeed, bool speedAvailable) {
    m_data=data;
    const double fraction=progressFraction(data);
    const double input=filteredSpeed>=0?filteredSpeed:data["speed"].toDouble();
    m_targetSpeed=std::isfinite(input)?qMax(0.0,input):0;
    const bool running=data["state"].toString()=="running";
    if(!m_initialized) {
        m_fraction=fraction;m_speed=m_targetSpeed;
        m_frameAt=m_clock.elapsed()/1000.0;
        m_initialized=true;
    }
    if(!m_speedInitialized && speedAvailable) {
        // Seed both the number and the curve once. Unknown startup samples
        // are not measured zeroes, and must never create a false ramp/history.
        m_speed=m_targetSpeed;m_velocity=0;m_speedInitialized=true;
    }
    m_history.truncate(fraction);
    if(fraction<m_targetFraction || !running) {m_fraction=fraction;m_progressVelocity=0;}
    m_targetFraction=fraction;
    if(running && isVisible() && !window()->isMinimized()) {
        if(!m_animation.isActive()) {m_frameAt=m_clock.elapsed()/1000.0;m_animation.start();}
    } else {
        m_animation.stop();m_velocity=m_progressVelocity=0;
    }
    rememberSample();
    refreshSpeedLabel();
    if(frameChanged)frameChanged();
    update();
}
void SpeedGraph::rememberSample() {
    if(!m_speedInitialized) return;
    m_history.append(m_fraction,m_speed);
    // One grow-only scale for the whole job, based on displayed observations.
    // Never animate a different scale or make room for an unseen target spike.
    m_scale=qMax(m_scale,m_speed);
}
void SpeedGraph::animate() {
    if(!isVisible() || window()->isMinimized() || m_data["state"].toString()!="running") {m_animation.stop();return;}
    const double now=m_clock.elapsed()/1000.0;
    const double dt=qBound(0.0,now-m_frameAt,.1);m_frameAt=now;
    GraphMotion::advance(m_speed,m_velocity,m_targetSpeed,dt,GraphMotion::speedResponse(m_speed,m_targetSpeed));
    // Continuous X velocity avoids elbows at each batched byte report. The
    // target remains confirmed progress; this never predicts additional work.
    GraphMotion::advance(m_fraction,m_progressVelocity,m_targetFraction,dt,12);
    const double tolerance=qMax(1.0,m_targetSpeed*.001);
    if(std::abs(m_speed-m_targetSpeed)<tolerance && std::abs(m_velocity)<tolerance &&
       std::abs(m_fraction-m_targetFraction)<.00001) {
        m_speed=m_targetSpeed;m_fraction=m_targetFraction;
        m_velocity=m_progressVelocity=0;m_animation.stop();
    }
    rememberSample();
    refreshSpeedLabel();
    if(frameChanged)frameChanged();
    update();
}
void SpeedGraph::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if(m_data["state"].toString()=="running") {m_frameAt=m_clock.elapsed()/1000.0;m_animation.start();}
}
void SpeedGraph::hideEvent(QHideEvent *event) {
    m_animation.stop();m_velocity=m_progressVelocity=0;QWidget::hideEvent(event);
}
void SpeedGraph::paintEvent(QPaintEvent *) {
    QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
    const QRectF frame=m_compact?QRectF(rect()):QRectF(0.5,0.5,width()-1.0,height()-1.0);
    // Keep the original 80-pixel plot below a separate text band. Nothing
    // from the grid, curve, fill or progress boundary enters the label area.
    const QRectF plot=m_compact?frame:frame.adjusted(0,graphHeaderHeight,0,0);
    const QColor accent=accentColor(m_data);
    const double fraction=m_fraction;
    const double edge=plot.left()+plot.width()*fraction;
    if(m_compact) {
        const qreal radius=frame.height()/2;
        QPainterPath track;track.addRoundedRect(frame,radius,radius);
        p.fillPath(track,tone("winixcopy.track",QPalette::Mid));
        const QBrush fill(accent);
        if(fraction>0) {
            const QRectF completedRect(plot.left(),plot.top(),plot.width()*fraction,plot.height());
            const qreal completedRadius=qMin(radius,completedRect.width()/2);
            QPainterPath completed;completed.addRoundedRect(completedRect,completedRadius,completedRadius);
            p.save();p.setClipPath(track);p.fillPath(completed,fill);p.restore();
        }
        return;
    } else {
        p.fillRect(frame,tone("winixcopy.graph",QPalette::Base));
        const bool completed=completedSuccessfully(m_data);
        QColor completedTint=completed?progressGreen():tone("winixcopy.completedTint",QPalette::Highlight);completedTint.setAlpha(completed?32:18);
        p.fillRect(QRectF(plot.left(),plot.top(),plot.width()*fraction,plot.height()),completedTint);
        QColor gridColor=tone("winixcopy.grid",QPalette::Mid);gridColor.setAlpha(100);
        p.setPen(gridColor);
        for(int x=16;x<width();x+=16) p.drawLine(QPointF(x,plot.top()),QPointF(x,plot.bottom()));
        for(int y=graphHeaderHeight+16;y<height();y+=16) p.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
        const bool blueCurve=!completed && !m_data["error"].toInt() && m_data["state"].toString()!="paused";
        const QColor curveAccent=blueCurve?tone("winixcopy.curve",QPalette::Highlight):accent;
        QPainterPath curve;
        if(!m_history.samples().isEmpty()) {
            curve=m_history.path(plot,m_scale,true);
            QPainterPath area=curve; area.lineTo(edge,plot.bottom()); area.lineTo(curve.elementAt(0).x,plot.bottom()); area.closeSubpath();
            p.save();p.setClipRect(QRectF(plot.left(),plot.top(),plot.width()*fraction,plot.height()));
            if(blueCurve || completed) {
                QLinearGradient fill(plot.topLeft(),plot.bottomLeft());
                if(dark() && blueCurve) {
                    fill.setColorAt(0,tone("winixcopy.fillTop",QPalette::Highlight));
                    fill.setColorAt(.5,tone("winixcopy.fillMiddle",QPalette::Highlight));
                    fill.setColorAt(1,tone("winixcopy.fillBottom",QPalette::Base));
                } else {
                    QColor top=curveAccent,bottom=curveAccent;top.setAlpha(80);bottom.setAlpha(24);
                    fill.setColorAt(0,top);fill.setColorAt(1,bottom);
                }
                p.fillPath(area,fill);
            } else p.fillPath(area,accent);
            p.setPen(QPen(curveAccent,1,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPath(curve);p.restore();
        }
        // One boundary represents progress; there is no independent bottom progress strip.
        if(fraction>0 && fraction<1) {p.setPen(tone("winixcopy.edge",QPalette::Mid));p.drawLine(QPointF(edge,plot.top()),QPointF(edge,plot.bottom()));}
    }
    p.setPen(borderColor());p.drawRect(frame);
}

