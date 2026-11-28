#include "colors.h"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "logscrollbarstyle.h"

#include <KColorUtils>
#include <KStatefulBrush>
#include <QAbstractScrollArea>
#include <QApplication>
#include <QEvent>
#include <QPainter>
#include <QProxyStyle>
#include <QScrollBar>
#include <QStyleFactory>
#include <QStyleOption>

namespace {
// Adapted from WinixExplorer's Explorer Experience scrollbar style
// (GPL-2.0-or-later). Keep Breeze's geometry, rounding and interaction colors;
// extend its 5.6-logical-pixel thumb treatment to the horizontal scrollbar.
class LogScrollBarStyle final : public QProxyStyle {
public:
    explicit LogScrollBarStyle(QStyle *base):QProxyStyle(base) {
        setObjectName(base->objectName());
        qApp->installEventFilter(this);
    }

    void drawComplexControl(ComplexControl control,const QStyleOptionComplex *option,QPainter *painter,const QWidget *widget) const override {
        if(control!=CC_ScrollBar||!option){QProxyStyle::drawComplexControl(control,option,painter,widget);return;}
        // Remove Breeze's track separator in both orientations, including RTL.
        QRect clip=option->rect;
        if(option->state.testFlag(State_Horizontal))clip.adjust(0,1,0,0);
        else if(option->direction==Qt::RightToLeft)clip.adjust(0,0,-1,0);
        else clip.adjust(1,0,0,0);
        painter->save();painter->setClipRect(clip,Qt::IntersectClip);
        QProxyStyle::drawComplexControl(control,option,painter,widget);
        painter->restore();
    }

    void drawControl(ControlElement element,const QStyleOption *option,QPainter *painter,const QWidget *widget) const override {
        const auto *bar=element==CE_ScrollBarSlider?qobject_cast<const QScrollBar*>(widget):nullptr;
        const auto *slider=bar?qstyleoption_cast<const QStyleOptionSlider*>(option):nullptr;
        if(!slider){QProxyStyle::drawControl(element,option,painter,widget);return;}
        auto thumb=*slider;
        if(WinixExplorer::Colors::dark())matchRestingThumbPalette(thumb,bar);
        const bool horizontal=thumb.orientation==Qt::Horizontal;
        constexpr int breezeThickness=8;
        constexpr qreal thickness=5.6;
        const QRect track=horizontal?thumb.rect.adjusted(0,1,0,0):
            (thumb.direction==Qt::RightToLeft?thumb.rect.adjusted(0,0,-1,0):thumb.rect.adjusted(1,0,0,0));
        const int nativeStart=horizontal?track.top()+(track.height()-breezeThickness)/2:track.left()+(track.width()-breezeThickness)/2;
        const QTransform toDevice=painter->deviceTransform();
        const qreal scale=horizontal?toDevice.m22():toDevice.m11();
        const qreal deviceStart=horizontal?toDevice.map(QPointF(0,nativeStart)).y():toDevice.map(QPointF(nativeStart,0)).x();
        const int deviceThickness=qMax(1,qRound(thickness*scale));
        const int alignedStart=qRound(deviceStart+(breezeThickness*scale-deviceThickness)/2);
        const qreal offset=nativeStart+(alignedStart-deviceStart)/scale;
        const qreal factor=deviceThickness/(breezeThickness*scale);
        // Snap to full device pixels without reducing the native mouse target.
        painter->save();
        painter->translate(horizontal?0:offset,horizontal?offset:0);
        painter->scale(horizontal?1:factor,horizontal?factor:1);
        painter->translate(horizontal?0:-nativeStart,horizontal?-nativeStart:0);
        QProxyStyle::drawControl(element,&thumb,painter,widget);
        painter->restore();
    }

protected:
    bool eventFilter(QObject *object,QEvent *event) override {
        if(object==qApp&&event->type()==QEvent::ApplicationPaletteChange)
            m_focusBrush=KStatefulBrush(KColorScheme::View,KColorScheme::FocusColor);
        return QProxyStyle::eventFilter(object,event);
    }

private:
    void matchRestingThumbPalette(QStyleOptionSlider &slider,const QScrollBar *bar) const {
        if(!slider.state.testFlag(State_Enabled)||bar->underMouse()||bar->isSliderDown()||bar->hasFocus())return;
        const QWidget *parent=bar->parentWidget();
        const auto *area=qobject_cast<const QAbstractScrollArea*>(parent);
        if(!area&&parent)area=qobject_cast<const QAbstractScrollArea*>(parent->parentWidget());
        if(area&&area->hasFocus())return;
        QColor focus=m_focusBrush.brush(slider.palette).color();
        const qreal opacity=styleHint(SH_Widget_Animation_Duration,&slider,bar)>0?0.35:0.5;
        focus.setAlphaF(focus.alphaF()*opacity);
        slider.palette.setColor(QPalette::Window,KColorUtils::overlayColors(slider.palette.window().color(),focus));
        focus.setAlpha(0);slider.palette.setColor(QPalette::WindowText,focus);
    }
    KStatefulBrush m_focusBrush{KColorScheme::View,KColorScheme::FocusColor};
};
}

QStyle *createLogScrollBarStyle(QObject *parent){
    // Own a separate base style: a widget proxy must not take ownership of the
    // application's style. No WinixExplorer plugin or source is needed at runtime.
    auto *base=QStyleFactory::create(QStringLiteral("breeze"));
    if(!base)return nullptr;
    auto *style=new LogScrollBarStyle(base);style->setParent(parent);return style;
}
