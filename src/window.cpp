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
#include "windowcontrols_p.h"
#include "configfile.h"

using namespace WinixCopyUi;

void configureWinixCopyFont() {
    Q_INIT_RESOURCE(winixcopy_fonts);
    QString family;
    const auto installed = QFontDatabase::families();
    for (const auto &candidate : {QString("Segoe UI"), QString("Segoe UI Variable Text")}) {
        if (installed.contains(candidate, Qt::CaseInsensitive)) { family = candidate; break; }
    }
    if (family.isEmpty()) {
        QFontDatabase::addApplicationFont(":/winixcopy/fonts/selawk.ttf");
        QFontDatabase::addApplicationFont(":/winixcopy/fonts/selawksl.ttf");
        family = "Selawik";
    }
    QFont font(family);
    font.setPixelSize(12);
    font.setStyleStrategy(QFont::PreferAntialias);
    qApp->setFont(font);
}

ProgressWindow::ProgressWindow(std::function<void(QString,QString)> control,std::function<void(bool)> enable)
    :m_control(std::move(control)),m_enable(std::move(enable)) {
    m_customTitleBar=WinixCopyConfig::Snapshot(WinixCopyLog::configPath()).value("Window/WindowsStyleTitleBar",true).toBool();
    setWindowFlags(m_customTitleBar?Qt::WindowFlags(Qt::Window|Qt::FramelessWindowHint)
        :Qt::WindowFlags(Qt::Window|Qt::CustomizeWindowHint|Qt::WindowTitleHint|Qt::WindowSystemMenuHint
            |Qt::WindowMinimizeButtonHint|Qt::WindowCloseButtonHint));
    setAttribute(Qt::WA_TranslucentBackground,m_customTitleBar);
    setWindowTitle("Winix Copy");setWindowIcon(qApp->windowIcon().isNull()?QIcon::fromTheme("org.winix.Copy",QIcon::fromTheme("edit-copy")):qApp->windowIcon());
    resize(dialogWidth,350);updatePalette();
    auto *column=new QVBoxLayout(this);column->setContentsMargins(1,1,1,1);column->setSpacing(0);column->setSizeConstraint(QLayout::SetNoConstraint);
    m_caption=new CaptionBar(this);m_caption->setObjectName("windowsTitleBar");column->addWidget(m_caption);m_caption->setVisible(m_customTitleBar);
    m_status=new QLabel;m_status->setObjectName("integrationStatus");m_status->setWordWrap(true);m_status->setContentsMargins(26,6,26,6);m_status->hide();column->addWidget(m_status);
    m_scroll=new QScrollArea;m_scroll->setObjectName("operationsScrollArea");m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(false);m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);m_scroll->setAlignment(Qt::AlignTop|Qt::AlignLeft);
    m_scroll->setMinimumSize(0,0);m_scroll->setAutoFillBackground(false);m_scroll->viewport()->setAutoFillBackground(false);
    if(auto *style=createLogScrollBarStyle(m_scroll))m_scroll->verticalScrollBar()->setStyle(style);
    // An explicit scroll between a queued fit and its layout pass supersedes
    // the saved anchor. Geometry changes during fitting still preserve it.
    connect(m_scroll->verticalScrollBar(),&QScrollBar::valueChanged,this,[this]{
        if(!m_fitting){m_anchor.clear();if(m_fitPending)rememberAnchor();}
    });
    m_progressPanel=new QWidget;m_progressPanel->setObjectName("progressPanel");
    m_jobs=new QVBoxLayout(m_progressPanel);m_jobs->setContentsMargins(0,0,0,0);m_jobs->setSpacing(0);m_jobs->setAlignment(Qt::AlignTop);m_jobs->setSizeConstraint(QLayout::SetNoConstraint);
    m_empty=new QWidget;auto *idle=new QVBoxLayout(m_empty);idle->setContentsMargins(26,16,26,18);
    auto *message=new QLabel(tr("No file operations in progress."));message->setWordWrap(true);idle->addWidget(message);
    m_enabled=new QCheckBox(tr("Enable Winix Copy"));idle->addWidget(m_enabled);m_jobs->addWidget(m_empty);
    connect(m_enabled,&QCheckBox::toggled,this,[this](bool value){m_enable(value);});
    m_scroll->setWidget(m_progressPanel);column->addWidget(m_scroll,1);
    m_sizeGrip=new QSizeGrip(this);m_sizeGrip->setObjectName("windowSizeGrip");m_sizeGrip->setFixedSize(16,16);
    auto *escape=new QShortcut(QKeySequence(Qt::Key_Escape),this);connect(escape,&QShortcut::activated,this,[this]{close();});
    WinixCopyConfig::Snapshot preferences(WinixCopyLog::configPath());
    const auto saved=preferences.value("Window/NormalGeometry").toRect();
    if(saved.isValid()){m_fitting=true;move(boundedNormal(QRect(saved.topLeft(),QSize(dialogWidth,162))).topLeft());m_fitting=false;m_placed=true;}
    // Visibility, height and column choices belong to an operation, never to
    // the next job or a restarted viewer. Retire the shared-panel preferences.
    if(preferences.contains("Window/LogsVisible")||preferences.contains("Window/LogSplitter")||preferences.contains("Window/Size"))
        WinixCopyConfig::update(WinixCopyLog::configPath(),{},{"Window/LogsVisible","Window/LogSplitter","Window/Size"});
    fitContents();updateResizeControls();qApp->installEventFilter(this);watchScreen();
}
ProgressWindow::~ProgressWindow(){saveGeometryPreferences();}
bool ProgressWindow::logsVisible()const{
    return std::any_of(cards.cbegin(),cards.cend(),[](const JobCard *card){return card->logsVisible();});
}
bool ProgressWindow::canResize()const{return logsVisible()||m_scrollGutter>0||m_manualSize;}
bool ProgressWindow::canMaximize()const{
    return logsVisible()||m_preferredFrameHeight>=screen()->availableGeometry().height();
}
void ProgressWindow::resizeLog(const QString &token,int requested){
    auto *target=cards.value(token);if(!target||!target->logsVisible())return;
    auto *panel=target->findChild<QWidget*>("fileLogPanel");
    const int wanted=qBound(160,requested,qMax(160,screen()->availableGeometry().height()-captionHeight-48));
    const int delta=wanted-panel->height();if(!delta)return;
    rememberAnchor();
    // Commit the displayed sizes before changing one operation so another
    // operation's preferred height does not change as a side effect of drag.
    for(auto *card:cards)if(card->logsVisible())card->setLogHeight(card->findChild<QWidget*>("fileLogPanel")->height());
    target->setLogHeight(wanted);m_manualSize=true;m_manualHeight=true;
    const QRect area=screen()->availableGeometry().adjusted(8,8,-8,-8);
    // Restoring from a full-screen pane should also release overflow left by
    // an earlier upward drag; when the new content fits, no scroll is needed.
    const int overflow=isMaximized()&&delta<0?m_scroll->verticalScrollBar()->maximum():0;
    const int desired=qBound(qMin(320,area.height()),height()+delta+overflow,area.height());
    if(isMaximized()&&delta<0){
        QRect normal=m_normalRect.isValid()?m_normalRect:normalGeometry();normal.setHeight(desired);
        m_normalRect=boundedNormal(normal);toggleMaximize();
    }
    else if(!isMaximized()){m_fitting=true;resize(width(),desired);m_fitting=false;}
    fitContents();
}
int ProgressWindow::automaticHeightLimit()const{
    const int workHeight=screen()->availableGeometry().height();
    return qMax(1,qMin(workHeight-16,workHeight*4/5));
}
QRect ProgressWindow::boundedNormal(const QRect &requested)const{
    const auto *display=screen()?screen():QGuiApplication::primaryScreen();
    const QRect available=display?display->availableGeometry().adjusted(8,8,-8,-8):QRect(8,8,1904,1064);
    QSize size=requested.size();
    if(!size.isValid()||(size.width()>=available.width()-16&&size.height()>=available.height()-16))size=QSize(qMin(900,available.width()*3/4),qMin(640,available.height()*3/4));
    size=size.expandedTo(QSize(qMin(dialogWidth,available.width()),qMin(m_customTitleBar?162:162-captionHeight,available.height()))).boundedTo(available.size());
    return QRect(QPoint(qBound(available.left(),requested.x(),available.right()-size.width()+1),qBound(available.top(),requested.y(),available.bottom()-size.height()+1)),size);
}
void ProgressWindow::watchScreen(){
    disconnect(m_screenConnection);
    if(screen())m_screenConnection=connect(screen(),&QScreen::availableGeometryChanged,this,[this]{scheduleFit();});
}
void ProgressWindow::toggleMaximize(){
    if(!isMaximized()&&!canMaximize())return;
    m_manualSize=true;m_manualHeight=true;
    const auto generation=++m_geometryGeneration;
    if(isMaximized()){
        const QRect target=boundedNormal(m_normalRect.isValid()?m_normalRect:normalGeometry());
        m_maximizePending=true;m_wasMaximized=false;showNormal();
        QTimer::singleShot(0,this,[this,target,generation]{if(generation!=m_geometryGeneration)return;m_fitting=true;setGeometry(target);m_fitting=false;scheduleFit();});
        QTimer::singleShot(180,this,[this,target,generation]{if(generation!=m_geometryGeneration)return;if(!isMaximized()){m_fitting=true;setGeometry(target);m_fitting=false;m_normalRect=target;}m_maximizePending=false;fitContents();saveGeometryPreferences();});
    }else{
        m_normalRect=boundedNormal(geometry());m_maximizePending=true;m_wasMaximized=true;showMaximized();
        QTimer::singleShot(180,this,[this,generation]{if(generation!=m_geometryGeneration)return;m_maximizePending=false;scheduleFit();saveGeometryPreferences();});
    }
}
void ProgressWindow::resetForNewOperation(){resetProgressSize();}
void ProgressWindow::resetProgressSize(){
    const auto generation=++m_geometryGeneration;
    const bool restoring=isMaximized()||isMinimized()||m_maximizePending;
    m_maximizePending=restoring;m_wasMaximized=false;m_manualSize=false;m_manualHeight=false;
    if(m_resizeEdges){m_resizeEdges={};releaseMouse();}
    if(restoring)showNormal();
    fitContents();m_normalRect=geometry();updateResizeControls();
    if(restoring)QTimer::singleShot(180,this,[this,generation]{if(generation!=m_geometryGeneration)return;m_maximizePending=false;if(!logsVisible())fitContents();saveGeometryPreferences(true);});
    else saveGeometryPreferences(true);
}
void ProgressWindow::updateResizeControls(){
    const bool resizable=canResize();
    if(auto *maximize=m_caption->findChild<QAbstractButton*>("maximizeButton"))maximize->setEnabled(isMaximized()||canMaximize());
    // Update native hints without hiding/recreating the widget during a job.
    // Wayland compositors also infer availability from the min/max size constraints.
    auto flags=windowFlags();
    flags.setFlag(Qt::WindowMaximizeButtonHint,isMaximized()||canMaximize());
    if(!m_customTitleBar&&flags!=windowFlags()){
        overrideWindowFlags(flags);
        if(windowHandle())windowHandle()->setFlags(flags);
    }
    m_sizeGrip->setVisible(m_customTitleBar&&resizable&&!isMaximized());
    if(!resizable){if(m_resizeEdges){m_resizeEdges={};releaseMouse();}unsetCursor();}
}
void ProgressWindow::saveGeometryPreferences(bool force){
    if(!force&&!m_manualSize&&!m_positionChanged)return;
    if(!isMaximized()&&!isMinimized()&&!m_maximizePending)m_normalRect=boundedNormal(geometry());
    WinixCopyConfig::update(WinixCopyLog::configPath(),{{"Window/NormalGeometry",m_normalRect},{"Window/Maximized",isMaximized()||m_wasMaximized}});
}
void ProgressWindow::loggingFailure(const QString &path,const QString &message){for(auto *card:cards)card->loggingFailure(path,message);}
QJsonObject ProgressWindow::logPresentation()const{
    QJsonArray operations;for(auto *card:cards)operations.append(card->logPresentation());
    auto *selected=cards.value(m_logToken,nullptr);
    if(!selected&&!cards.isEmpty())selected=cards.last();
    QJsonObject result=selected?selected->logPresentation():QJsonObject{{"token",""},{"path",""},{"rows",0},{"completedItems",0},{"cachedRows",0},{"status",""}};
    result["visible"]=logsVisible();result["operations"]=operations;
    result["scrollMaximum"]=m_scroll->verticalScrollBar()->maximum();result["scrollPosition"]=m_scroll->verticalScrollBar()->value();
    result["contentWidth"]=m_progressPanel->width();result["contentHeight"]=m_progressPanel->height();
    result["viewportHeight"]=m_scroll->viewport()->height();result["scrollGutter"]=m_scrollGutter;
    result["automaticHeightLimit"]=automaticHeightLimit();result["manualSize"]=m_manualSize;
    result["manualHeight"]=m_manualHeight;
    return result;
}
void ProgressWindow::updatePalette(){
    QPalette colors=qApp->palette();if(dark()){colors.setColor(QPalette::Window,bodyColor());colors.setColor(QPalette::WindowText,textColor());colors.setColor(QPalette::Text,textColor());}if(palette()!=colors)setPalette(colors);
}
bool ProgressWindow::event(QEvent *event){
    if(event->type()==QEvent::ApplicationPaletteChange||event->type()==QEvent::PaletteChange)updatePalette();
    if(event->type()==QEvent::ScreenChangeInternal||event->type()==QEvent::DevicePixelRatioChange){watchScreen();scheduleFit();}
    if(event->type()==QEvent::WindowStateChange&&!isMinimized()){m_wasMaximized=isMaximized();if(m_caption)m_caption->update();if(m_sizeGrip)updateResizeControls();scheduleFit();}
    if(event->type()==QEvent::Resize&&m_sizeGrip){m_sizeGrip->move(width()-17,height()-17);m_sizeGrip->raise();}
    if(!m_fitting&&isVisible()&&!isMaximized()&&!isMinimized()&&!m_maximizePending){
        if(event->type()==QEvent::Resize&&m_scroll){if(canResize()){m_manualSize=true;if(static_cast<QResizeEvent*>(event)->oldSize().height()!=height())m_manualHeight=true;m_normalRect=geometry();}scheduleFit();}
        if(event->type()==QEvent::Move){m_positionChanged=true;m_normalRect=geometry();}
    }
    return QWidget::event(event);
}
bool ProgressWindow::eventFilter(QObject*object,QEvent*event){
    auto *widget=qobject_cast<QWidget*>(object);
    if(!widget||widget->window()!=this)return QWidget::eventFilter(object,event);
    if(event->type()==QEvent::Show||event->type()==QEvent::ChildPolished)widget->setMouseTracking(true);
    if(!m_customTitleBar||isMaximized()||!canResize()||widget->objectName()=="logHeightHandle"
        ||(QWidget::mouseGrabber()&&QWidget::mouseGrabber()->objectName()=="logHeightHandle"))return QWidget::eventFilter(object,event);
    if(event->type()==QEvent::MouseMove||event->type()==QEvent::MouseButtonPress||event->type()==QEvent::MouseButtonRelease){
        auto *mouse=static_cast<QMouseEvent*>(event);const QPoint global=mouse->globalPosition().toPoint(),pos=mapFromGlobal(global);Qt::Edges edges;
        if(rect().contains(pos)){
            if(pos.x()<8)edges|=Qt::LeftEdge;else if(pos.x()>=width()-8)edges|=Qt::RightEdge;
            if(pos.y()<8)edges|=Qt::TopEdge;else if(pos.y()>=height()-8)edges|=Qt::BottomEdge;
        }
        if(event->type()==QEvent::MouseMove&&m_resizeEdges){
            const auto delta=global-m_resizeStart;QRect rect=m_resizeRect;
            if(m_resizeEdges&Qt::LeftEdge)rect.setLeft(qMin(rect.right()-minimumWidth()+1,rect.left()+delta.x()));
            if(m_resizeEdges&Qt::RightEdge)rect.setRight(qMax(rect.left()+minimumWidth()-1,rect.right()+delta.x()));
            if(m_resizeEdges&Qt::TopEdge)rect.setTop(qMin(rect.bottom()-minimumHeight()+1,rect.top()+delta.y()));
            if(m_resizeEdges&Qt::BottomEdge)rect.setBottom(qMax(rect.top()+minimumHeight()-1,rect.bottom()+delta.y()));
            setGeometry(rect);return true;
        }
        if(event->type()==QEvent::MouseButtonRelease&&m_resizeEdges){m_resizeEdges={};releaseMouse();saveGeometryPreferences();return true;}
        if(event->type()==QEvent::MouseMove){
            if(edges){const bool horizontal=edges&(Qt::LeftEdge|Qt::RightEdge),vertical=edges&(Qt::TopEdge|Qt::BottomEdge);
                widget->setCursor(horizontal&&vertical?((edges==(Qt::LeftEdge|Qt::TopEdge)||edges==(Qt::RightEdge|Qt::BottomEdge))?Qt::SizeFDiagCursor:Qt::SizeBDiagCursor):(horizontal?Qt::SizeHorCursor:Qt::SizeVerCursor));
            }else if(widget->objectName()!="logHeightHandle")widget->unsetCursor();
        }
        if(event->type()==QEvent::MouseButtonPress&&mouse->button()==Qt::LeftButton&&edges){
            m_manualSize=true;
            if(windowHandle()&&windowHandle()->startSystemResize(edges))return true;
            m_resizeEdges=edges;m_resizeStart=global;m_resizeRect=geometry();grabMouse();return true;
        }
    }
    return QWidget::eventFilter(object,event);
}
void ProgressWindow::rememberAnchor(){
    if(m_anchor||!m_scroll)return;
    const int top=m_scroll->verticalScrollBar()->value();
    for(int i=0;i<m_jobs->count();++i)if(auto *card=dynamic_cast<JobCard*>(m_jobs->itemAt(i)->widget()))if(card->y()+card->height()>top){m_anchor=card;m_anchorOffset=card->y()-top;break;}
}
void ProgressWindow::restoreAnchor(){
    if(m_anchor)m_scroll->verticalScrollBar()->setValue(m_anchor->y()-m_anchorOffset);
    m_anchor.clear();
}
void ProgressWindow::scheduleFit(){
    if(!m_scroll||m_fitting)return;
    m_fitDirty=true;
    if(m_fitPending||!isVisible()||isMinimized())return;
    rememberAnchor();m_fitPending=true;
    QTimer::singleShot(0,this,[this]{if(!m_fitPending)return;fitContents();});
}
void ProgressWindow::fitContents(){
    if(!m_scroll||m_fitting)return;
    m_fitPending=false;
    if(m_layoutReady&&(!isVisible()||isMinimized())){m_fitDirty=true;return;}
    m_layoutReady=true;m_fitDirty=false;
    rememberAnchor();m_fitting=true;
    const QRect available=screen()->availableGeometry().adjusted(8,8,-8,-8);
    const bool logsOpen=logsVisible(),manual=m_manualSize;
    const int automaticLimit=automaticHeightLimit();
    const int minimumFrameHeight=162-(m_customTitleBar?0:captionHeight);
    const int minimumLogFrameHeight=320-(m_customTitleBar?0:captionHeight);
    const int extent=m_scroll->verticalScrollBar()->sizeHint().width();
    const int baseWidth=(isMaximized()||manual)?width()-m_scrollGutter:dialogWidth;
    QVector<JobCard*> ordered;
    for(int i=0;i<m_jobs->count();++i)if(auto *card=dynamic_cast<JobCard*>(m_jobs->itemAt(i)->widget())){card->setSeparator(!ordered.isEmpty());ordered.append(card);}
    int contentWidth=qMax(1,qMin(baseWidth,available.width())-2),preferredHeight=0,chrome=0,targetHeight=0,targetWidth=0;
    bool scrolling=false;
    for(int pass=0;pass<3;++pass){
        preferredHeight=0;
        for(auto *card:ordered)preferredHeight+=card->measureHeightForWidth(contentWidth);
        if(ordered.isEmpty())preferredHeight=m_empty->sizeHint().height();
        chrome=(m_customTitleBar?captionHeight:0)+2+(!m_status->isHidden()?(m_status->hasHeightForWidth()?m_status->heightForWidth(contentWidth):m_status->sizeHint().height()):0);
        const int fittedHeight=qMax(minimumFrameHeight,chrome+preferredHeight);
        targetHeight=isMaximized()?height():(m_manualHeight?qBound(qMin(logsOpen?minimumLogFrameHeight:minimumFrameHeight,available.height()),height(),available.height()):qMin(fittedHeight,automaticLimit));
        // Without a lower pane, vertical enlargement ends at the actual upper
        // content. With logs, every surplus pixel is owned by those panes.
        if(!logsOpen){if(fittedHeight<height()&&fittedHeight<=automaticLimit)m_manualHeight=false;targetHeight=qMin(targetHeight,fittedHeight);}
        scrolling=preferredHeight>targetHeight-chrome;
        targetWidth=isMaximized()?width():qMin(baseWidth+(scrolling?extent:0),available.width());
        const int nextWidth=qMax(1,targetWidth-2-(scrolling?extent:0));
        if(nextWidth==contentWidth)break;
        contentWidth=nextWidth;
    }
    m_preferredFrameHeight=qMax(minimumFrameHeight,chrome+preferredHeight);
    const int spare=logsOpen?qMax(0,targetHeight-chrome-preferredHeight):0;
    int openCount=0;for(auto *card:ordered)if(card->logsVisible())++openCount;
    int remainder=spare;
    for(auto *card:ordered){int extra=0;if(card->logsVisible()){extra=remainder/openCount;remainder-=extra;--openCount;}card->fitToWidth(contentWidth,extra);}
    m_jobs->activate();
    m_scrollGutter=scrolling?extent:0;
    m_scroll->setVerticalScrollBarPolicy(scrolling?Qt::ScrollBarAlwaysOn:Qt::ScrollBarAlwaysOff);
    m_progressPanel->setFixedSize(contentWidth,preferredHeight+spare);
    // Unmaximize before tightening native height constraints. On Wayland,
    // constraining an already-maximized surface can leave KWin maximized while
    // Qt reports normal state, so a later showNormal() sends no unset request.
    if(isMaximized()&&!logsOpen&&!canMaximize()&&!m_maximizePending){
        QRect normal=m_normalRect.isValid()?m_normalRect:normalGeometry();normal.setHeight(targetHeight);
        m_normalRect=boundedNormal(normal);
        m_fitting=false;toggleMaximize();return;
    }
    if(logsOpen||scrolling||manual||isMaximized()){
        setMaximumSize(QWIDGETSIZE_MAX,logsOpen?QWIDGETSIZE_MAX:qMax(minimumFrameHeight,chrome+preferredHeight));
        setMinimumSize(qMin(dialogWidth,available.width()),qMin(logsOpen?minimumLogFrameHeight:minimumFrameHeight,manual?available.height():automaticLimit));
    }else setFixedSize(targetWidth,targetHeight);
    if(!isMaximized()){
        resize(targetWidth,targetHeight);
        const QPoint origin(qBound(available.left(),x(),available.right()-width()+1),qBound(available.top(),y(),available.bottom()-height()+1));
        if(pos()!=origin)move(origin);
    }
    layout()->activate();m_jobs->activate();restoreAnchor();updateResizeControls();m_fitting=false;
}
void ProgressWindow::updateJob(const QString &token,const QJsonObject &data){
    auto *card=cards.value(token,nullptr);if(card&&card->data==data&&!card->reportingSuspended())return;
    if(!card){
        applyTitleBarPreference();
        m_closeRequested=false;
        const auto previous=cards.keys();
        if(autoCloseEnabled())for(const auto &old:previous){
            const auto *card=cards.value(old);
            const bool cancelled=card->data["state"].toString()=="stopped"&&card->data["error"].toInt()==1;
            if((completedSuccessfully(card->data)||cancelled)&&!card->logsVisible())removeJob(old);
        }
        const bool first=cards.isEmpty();rememberAnchor();
        if(!logsVisible())m_logToken=token;
        card=new JobCard([this,token](const QString &action){if(action=="dismiss")removeJob(token);else m_control(token,action);});
        card->setProperty("operationToken",token);
        card->logResizeRequested=[this,token](int h){resizeLog(token,h);};
        card->geometryChanged=[this]{scheduleFit();};card->progressChanged=[this]{refreshCaption();};
        card->logVisibilityChanged=[this,token]{
            m_logToken=token;updateResizeControls();
            if(auto *job=cards.value(token);job&&!job->logsVisible()&&job->property("expired").toBool()){QTimer::singleShot(0,this,[this,token]{expireJob(token);});}
            fitContents();
        };
        cards.insert(token,card);m_jobs->addWidget(card);m_empty->hide();card->updateData(data);
        if(first){m_logToken=token;resetForNewOperation();}else fitContents();
        // Every new live operation restores and presents the shared window.
        // Updates to existing cards keep the user's minimize/hide choice.
        if(data["state"].toString()!="stopped")reveal();
    }else card->updateData(data);
    refreshCaption();refreshStatus();
}
void ProgressWindow::refreshStatus(){
    QString text=m_integrationStatus;
    if(m_closeRequested){
        bool active=false,unsupported=false;
        for(auto *card:cards)if(card->data["state"].toString()!="stopped"){
            active=true;unsupported|=!card->data["killable"].toBool();
        }
        if(active)text=unsupported?tr("Some operations cannot be cancelled by their application. They remain visible until they finish."):tr("Cancelling operations…");
        else m_closeRequested=false;
    }
    if(m_status->text()==text&&m_status->isHidden()==text.isEmpty())return;
    m_status->setText(text);m_status->setVisible(!text.isEmpty());scheduleFit();
}
void ProgressWindow::refreshCaption(){
    int running=0,percent=0;bool paused=false;
    for(auto *card:std::as_const(cards))if(card->data["state"].toString()!="stopped"){++running;percent+=card->displayedPercent();paused=card->data["state"].toString()=="paused";}
    QString title="Winix Copy";
    if(running==1)title=paused?tr("Paused - %1% complete").arg(percent):tr("%1% complete").arg(percent);
    else if(running>1)title=tr("%1 operations").arg(running);
    m_caption->label->setText(title);setWindowTitle(running?title+" — Winix Copy":title);
}
bool ProgressWindow::autoCloseEnabled()const{
    return WinixCopyConfig::Snapshot(WinixCopyLog::configPath()).value("Window/AutoClose",true).toBool();
}
void ProgressWindow::applyTitleBarPreference(){
    WinixCopyConfig::Snapshot preferences(WinixCopyLog::configPath());
    const bool custom=preferences.value("Window/WindowsStyleTitleBar",true).toBool();
    if(custom==m_customTitleBar)return;
    const bool visible=isVisible(),fitting=m_fitting;
    const auto state=windowState();const auto current=geometry();const auto normal=m_normalRect;
    const bool manual=m_manualSize,manualHeight=m_manualHeight;
    m_fitting=true;
    m_customTitleBar=custom;
    // Recreating a Wayland decoration can reset the compositor's size hints.
    // Release then reapply them in fitContents(), even when the final values match.
    setMinimumSize(0,0);setMaximumSize(QWIDGETSIZE_MAX,QWIDGETSIZE_MAX);
    const Qt::WindowFlags decorations=Qt::FramelessWindowHint|Qt::CustomizeWindowHint|Qt::WindowTitleHint
        |Qt::WindowSystemMenuHint|Qt::WindowMinMaxButtonsHint|Qt::WindowCloseButtonHint;
    auto flags=windowFlags()&~decorations;
    flags|=custom?Qt::WindowFlags(Qt::FramelessWindowHint)
        :Qt::WindowFlags(Qt::CustomizeWindowHint|Qt::WindowTitleHint|Qt::WindowSystemMenuHint|Qt::WindowMinimizeButtonHint|Qt::WindowCloseButtonHint);
    setWindowFlags(flags);
    setAttribute(Qt::WA_TranslucentBackground,custom);
    m_caption->setVisible(custom);
    setGeometry(current);setWindowState(state);
    if(visible)show();
    m_normalRect=normal;m_manualSize=manual;m_manualHeight=manualHeight;m_fitting=fitting;
    m_fitDirty=true;fitContents();updateResizeControls();update();
}
void ProgressWindow::refreshWindowPreferences(){
    applyTitleBarPreference();
    if(!autoCloseEnabled())return;
    for(auto it=cards.cbegin();it!=cards.cend();++it)if(completedSuccessfully(it.value()->data)){
        const QString token=it.key();const QPointer<JobCard> card=it.value();
        QTimer::singleShot(2500,this,[this,token,card]{if(card && cards.value(token)==card)expireJob(token);});
    }
}
void ProgressWindow::expireJob(const QString &token){
    if(!autoCloseEnabled())return;
    auto *card=cards.value(token);if(!card||!completedSuccessfully(card->data))return;
    if(card->logsVisible())card->setProperty("expired",true);else removeJob(token);
}
void ProgressWindow::removeJob(const QString &token){
    rememberAnchor();
    if(auto *card=cards.take(token)){
        const int index=m_jobs->indexOf(card);
        JobCard *next=nullptr;
        for(int i=index+1;i<m_jobs->count()&&!next;++i)next=dynamic_cast<JobCard*>(m_jobs->itemAt(i)->widget());
        if(m_anchor==card){m_anchor=next;m_anchorOffset=0;}
        if(card->isAncestorOf(QApplication::focusWidget())&&next)next->findChild<QAbstractButton*>("detailsButton")->setFocus(Qt::OtherFocusReason);
        m_jobs->removeWidget(card);card->hide();card->geometryChanged={};card->progressChanged={};card->logVisibilityChanged={};card->logResizeRequested={};card->setParent(nullptr);card->deleteLater();
    }
    if(m_logToken==token)m_logToken=cards.isEmpty()?QString():cards.lastKey();
    m_empty->setVisible(cards.isEmpty());refreshCaption();refreshStatus();updateResizeControls();
    if(cards.isEmpty())resetProgressSize();else fitContents();
    if(cards.isEmpty())hide();
}
void ProgressWindow::clearJobs(){const auto tokens=cards.keys();for(const auto &token:tokens)removeJob(token);}
void ProgressWindow::suspendPresentation(){
    for(auto *card:std::as_const(cards))card->suspendReporting();
    hide();
}
void ProgressWindow::setIntegrationState(bool enabled,bool connected){
    QSignalBlocker blocker(m_enabled);m_enabled->setChecked(enabled);
    m_integrationStatus=!enabled?tr("Winix Copy is disabled."):(!connected?tr("Waiting for Plasma integration."):QString());refreshStatus();fitContents();
}
void ProgressWindow::reveal(bool activate,const QString &activationToken){
    if(!m_placed){const auto area=screen()->availableGeometry();m_fitting=true;move(boundedNormal(QRect(area.topLeft()+QPoint(64,64),size())).topLeft());m_fitting=false;m_placed=true;}
    if(!isVisible()){if(m_wasMaximized)showMaximized();else show();watchScreen();}
    if(activate){
        if(isMinimized()){if(m_wasMaximized)showMaximized();else showNormal();}
        raise();
        // The trusted Plasma bridge supplies a fresh token for each new job.
        if(!activationToken.isEmpty())KWindowSystem::setCurrentXdgActivationToken(activationToken);
        if(KWindowSystem::isPlatformWayland()||KWindowSystem::isPlatformX11())KWindowSystem::activateWindow(windowHandle());
        else activateWindow();
        if(!activationToken.isEmpty())KWindowSystem::setCurrentXdgActivationToken({});
    }
}
void ProgressWindow::closeEvent(QCloseEvent *event){
    saveGeometryPreferences();m_closeRequested=true;event->ignore();
    // Take identities first: a native callback may remove a card synchronously.
    const auto tokens=cards.keys();
    for(const auto &token:tokens)if(auto *card=cards.value(token)){
        if(card->data["state"].toString()=="stopped")removeJob(token);
        else if(card->data["killable"].toBool())m_control(token,"cancel");
    }
    refreshStatus();
    if(cards.isEmpty())hide();
    else if(!isVisible())reveal(false);
}
void ProgressWindow::showEvent(QShowEvent *event){
    QWidget::showEvent(event);
    if(m_fitDirty)fitContents();
}
void ProgressWindow::paintEvent(QPaintEvent *){QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setPen(QPen(bodyColor(),1));p.setBrush(bodyColor());if(m_customTitleBar)p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),8,8);else p.drawRect(rect());}
