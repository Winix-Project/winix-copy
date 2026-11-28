// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "window.h"
#include "window_p.h"
#include <QAbstractButton>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainterPath>
#include <QWindow>

class GlyphButton : public QAbstractButton {
public:
    enum Glyph { Pause, Play, Cancel, Minimize, Maximize, Close };
    explicit GlyphButton(Glyph glyph, QWidget *parent = nullptr) : QAbstractButton(parent), m_glyph(glyph) {
        setFixedSize(30, 28);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
    }
    void setGlyph(Glyph glyph) { m_glyph = glyph; update(); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (underMouse() && isEnabled()) p.fillRect(rect(), m_glyph == Close ? WinixCopyUi::tone("winixcopy.closeHover",QPalette::Highlight) : (WinixCopyUi::tone("winixcopy.buttonHover",QPalette::Highlight)));
        QColor ink = isEnabled() ? (!WinixCopyUi::dark() && underMouse() ? qApp->palette().color(QPalette::HighlightedText) : WinixCopyUi::textColor()) : (WinixExplorer::Colors::color("winixcopy.disabled",qApp->palette(),QPalette::WindowText,QPalette::Disabled));
        const QPointF center(width() / 2.0, height() / 2.0);
        p.translate(center);
        p.setPen(QPen(ink, 1));
        switch (m_glyph) {
        case Pause:
            p.fillRect(QRectF(-4, -4.5, 3, 9), ink); p.fillRect(QRectF(1, -4.5, 3, 9), ink); break;
        case Play: {
            QPainterPath triangle; triangle.moveTo(-3, -5); triangle.lineTo(5, 0); triangle.lineTo(-3, 5); triangle.closeSubpath();
            p.fillPath(triangle, ink); break;
        }
        case Cancel: p.drawLine(QPointF(-3.5,-3.5),QPointF(3.5,3.5)); p.drawLine(QPointF(-3.5,3.5),QPointF(3.5,-3.5)); break;
        case Close: p.drawLine(QPointF(-4.5,-4.5),QPointF(4.5,4.5)); p.drawLine(QPointF(-4.5,4.5),QPointF(4.5,-4.5)); break;
        case Minimize: p.drawLine(QPointF(-5,0.5),QPointF(5,0.5)); break;
        case Maximize:
            if(window()->isMaximized()){p.drawRect(QRectF(-2.5,-5,8,8));p.fillRect(QRectF(-5,-2.5,8,8),WinixCopyUi::tone("winixcopy.caption",QPalette::Window));p.drawRect(QRectF(-5,-2.5,8,8));}
            else p.drawRect(QRectF(-4.5,-4.5,9,9));
            break;
        }
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) { p.resetTransform(); p.setPen(QPen(ink,1,Qt::DotLine)); p.drawRect(rect().adjusted(3,3,-4,-4)); }
    }
    void enterEvent(QEnterEvent *event) override { QAbstractButton::enterEvent(event); update(); }
    void leaveEvent(QEvent *event) override { QAbstractButton::leaveEvent(event); update(); }
private:
    Glyph m_glyph;
};

class CaptionBar : public QWidget {
public:
    explicit CaptionBar(QWidget *parent) : QWidget(parent) {
        setFixedHeight(WinixCopyUi::captionHeight);
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(29,0,0,0); row->setSpacing(0);
        label = new WinixCopyUi::ElidedLabel("Winix Copy"); label->setAlignment(Qt::AlignVCenter|Qt::AlignLeft); row->addWidget(label,1);
        auto *minimize = new GlyphButton(GlyphButton::Minimize); minimize->setFixedSize(46,WinixCopyUi::captionHeight); minimize->setToolTip(tr("Minimize")); minimize->setAccessibleName(tr("Minimize"));
        auto *maximize = new GlyphButton(GlyphButton::Maximize); maximize->setFixedSize(46,WinixCopyUi::captionHeight); maximize->setObjectName("maximizeButton");maximize->setToolTip(tr("Maximize or restore"));
        auto *close = new GlyphButton(GlyphButton::Close); close->setFixedSize(46,WinixCopyUi::captionHeight);close->setObjectName("closeButton");close->setToolTip(tr("Cancel all operations and close"));close->setAccessibleName(tr("Cancel all operations and close"));
        for(auto *button:{minimize,maximize,close})button->setFocusPolicy(Qt::NoFocus);
        row->addWidget(minimize); row->addWidget(maximize); row->addWidget(close);
        connect(minimize,&QAbstractButton::clicked,this,[this] { window()->showMinimized(); });
        connect(maximize,&QAbstractButton::clicked,this,[this] {static_cast<ProgressWindow*>(window())->toggleMaximize();});
        connect(close,&QAbstractButton::clicked,this,[this] { window()->close(); });
    }
    QLabel *label;
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        QPainterPath shape;shape.setFillRule(Qt::WindingFill);shape.addRoundedRect(QRectF(rect()),7,7);shape.addRect(QRectF(0,8,width(),height()-8));
        p.fillPath(shape,WinixCopyUi::tone("winixcopy.caption",QPalette::Window));
        p.setPen(WinixCopyUi::tone("winixcopy.historyOutline",QPalette::Mid)); p.setBrush(WinixCopyUi::tone("winixcopy.historyCircle",QPalette::Button)); p.drawEllipse(QRectF(7.5,7.5,14,14));
        p.setPen(QPen(WinixCopyUi::tone("winixcopy.historyInk",QPalette::ButtonText),1.2)); p.drawLine(QPointF(14.5,10),QPointF(14.5,14.5)); p.drawLine(QPointF(14.5,14.5),QPointF(17,16));
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && window()->windowHandle()) window()->windowHandle()->startSystemMove();
        QWidget::mousePressEvent(event);
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if(event->button()==Qt::LeftButton)static_cast<ProgressWindow*>(window())->toggleMaximize();
    }
};

class DetailsButton : public QAbstractButton {
public:
    explicit DetailsButton(QWidget *parent = nullptr) : QAbstractButton(parent) {
        setCheckable(true); setChecked(true); setFixedHeight(42); setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(tr("Show or hide operation details"));
        setMinimumWidth(148);
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),WinixCopyUi::bodyColor());

        p.setPen(QPen(WinixCopyUi::textColor(),0.9));
        const double cy=height()/2.0;
        const double offset=isChecked()?2:-2;
        p.drawLine(QPointF(31,cy+offset),QPointF(35,cy-offset)); p.drawLine(QPointF(35,cy-offset),QPointF(39,cy+offset));
        p.drawText(QRect(49,0,width()-54,height()),Qt::AlignVCenter|Qt::AlignLeft,isChecked()?tr("Fewer details"):tr("More details"));
        if(hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {p.setPen(QPen(WinixCopyUi::textColor(),1,Qt::DotLine));p.drawRect(QRect(26,11,110,20));}
    }
};

