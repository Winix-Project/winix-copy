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

using namespace WinixCopyUi;

namespace {
// Wrapping is measured explicitly before allocation. Advertising nested
// height-for-width here lets QBoxLayout replace the fixed upper height or the
// log's minimum with an intrinsic text/scroll-area hint, overlapping the parts.
class OperationUpper final : public QWidget {
public:
    bool hasHeightForWidth()const override{return false;}
};
}
JobCard::JobCard(std::function<void(QString)> command,QWidget *parent) : QWidget(parent) {
    m_clock.start();
    m_metricsTimer.setInterval(1000);
    connect(&m_metricsTimer,&QTimer::timeout,this,[this]{refreshMetrics();});
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    auto *layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(0);
    m_upper=new OperationUpper;m_upper->setObjectName("operationUpper");
    auto *upperLayout=new QVBoxLayout(m_upper);upperLayout->setContentsMargins(0,0,0,0);upperLayout->setSpacing(0);layout->addWidget(m_upper);
    auto *content=new QWidget;auto *body=new QVBoxLayout(content);body->setContentsMargins(26,14,26,14);body->setSpacing(0);
    auto *row=new QHBoxLayout;row->setContentsMargins(0,0,0,0);row->setSpacing(12);
    m_description=new ElidedLabel;m_description->setObjectName("operationDescription");m_description->setTextFormat(Qt::PlainText);m_description->setAlignment(Qt::AlignVCenter|Qt::AlignLeft);m_description->setFixedHeight(16);row->addWidget(m_description,1);
    m_pause=new GlyphButton(GlyphButton::Pause);m_pause->setObjectName("pauseButton");m_pause->setAccessibleName(tr("Pause or resume operation"));
    m_cancel=new GlyphButton(GlyphButton::Cancel);m_cancel->setObjectName("cancelButton");m_cancel->setToolTip(tr("Cancel this operation"));m_cancel->setAccessibleName(tr("Cancel operation"));
    row->addWidget(m_pause);row->addWidget(m_cancel);body->addLayout(row);
    m_percentage=new QLabel;m_percentage->setObjectName("percentage");QFont font=m_percentage->font();font.setPixelSize(16);font.setWeight(QFont::Normal);m_percentage->setFont(font);m_percentage->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);m_percentage->hide();body->addWidget(m_percentage);
    body->addSpacing(10);auto *progressSpacing=body->itemAt(body->count()-1)->spacerItem();
    connect(m_pause,&QAbstractButton::clicked,this,[this,command]{command(data["state"].toString()=="paused"?"resume":"pause");});
    connect(m_cancel,&QAbstractButton::clicked,this,[this,command]{command(data["state"].toString()=="stopped"?"dismiss":"cancel");});
    auto *progress=new QHBoxLayout;progress->setContentsMargins(0,0,0,0);progress->setSpacing(16);
    m_ring=new ProgressRing;progress->addWidget(m_ring,0,Qt::AlignBottom);
    m_graphPanel=new QWidget;m_graphPanel->setObjectName("graphPanel");
    auto *graphColumn=new QVBoxLayout(m_graphPanel);graphColumn->setContentsMargins(0,0,0,0);graphColumn->setSpacing(4);
    auto *currentItem=new QWidget;currentItem->setObjectName("currentItem");currentItem->setFixedHeight(16);
    auto *itemRow=new QHBoxLayout(currentItem);itemRow->setContentsMargins(0,0,0,0);itemRow->setSpacing(6);
    m_itemCaption=new QLabel;m_itemCaption->setObjectName("currentItemCaption");m_itemCaption->setTextFormat(Qt::PlainText);
    m_itemCaption->setAlignment(Qt::AlignVCenter|Qt::AlignLeft);itemRow->addWidget(m_itemCaption);
    m_file=new ElidedLabel;m_file->setObjectName("fileName");m_file->setTextFormat(Qt::PlainText);m_file->setProperty("elideMiddle",true);
    m_file->setAlignment(Qt::AlignVCenter|Qt::AlignLeft);itemRow->addWidget(m_file,1);graphColumn->addWidget(currentItem);
    m_graph=new SpeedGraph;graphColumn->addWidget(m_graph);progress->addWidget(m_graphPanel,1);body->addLayout(progress);
    m_graph->frameChanged=[this]{refreshProgress();};
    m_detailBox=new QWidget;m_detailBox->setObjectName("operationDetails");
    auto *details=new QGridLayout(m_detailBox);details->setContentsMargins(0,10,0,0);details->setHorizontalSpacing(12);details->setVerticalSpacing(0);details->setColumnStretch(1,1);
    auto addDetail=[&](const QString &title,const QString &objectName) {
        const int row=details->count()/2;
        auto *caption=new QLabel(title);caption->setTextFormat(Qt::PlainText);caption->setFixedHeight(16);caption->setAlignment(Qt::AlignVCenter|Qt::AlignLeft);
        auto *value=new ElidedLabel;value->setObjectName(objectName);value->setTextFormat(Qt::PlainText);value->setFixedHeight(16);value->setAlignment(Qt::AlignVCenter|Qt::AlignLeft);value->setAccessibleName(title);
        details->addWidget(caption,row,0);details->addWidget(value,row,1);
        return value;
    };
    m_size=addDetail(tr("Size:"),"transferSize");
    m_progress=addDetail(tr("Progress:"),"itemProgress");
    m_time=addDetail(tr("Time remaining:"),"timeRemaining");
    m_duration=addDetail(tr("Duration:"),"duration");
    m_source=addDetail(tr("Source:"),"sourcePath");m_source->setProperty("elideMiddle",true);
    m_destination=addDetail(tr("Destination:"),"destinationPath");m_destination->setProperty("elideMiddle",true);
    body->addWidget(m_detailBox);
    m_error=new QLabel;m_error->setObjectName("operationError");m_error->setWordWrap(true);m_error->setTextFormat(Qt::PlainText);m_error->setStyleSheet(errorStyle());m_error->hide();body->addWidget(m_error);
    upperLayout->addWidget(content);
    auto *footer=new QWidget;footer->setObjectName("operationFooter");
    auto *buttons=new QHBoxLayout(footer);buttons->setContentsMargins(0,0,18,0);buttons->setSpacing(0);
    m_details=new DetailsButton;m_details->setObjectName("detailsButton");buttons->addWidget(m_details,1);
    m_logButton=new QPushButton(tr("Show logs"));m_logButton->setObjectName("showLogsButton");
    m_logButton->setCheckable(true);m_logButton->setFlat(true);m_logButton->setMinimumHeight(30);buttons->addWidget(m_logButton);
    upperLayout->addWidget(footer);
    connect(m_details,&QAbstractButton::toggled,this,[this,body,progressSpacing,currentItem,graphColumn](bool show){
        m_detailBox->setVisible(show);m_ring->setVisible(show);currentItem->setVisible(show);
        graphColumn->setSpacing(show?4:0);m_percentage->setVisible(!show);
        body->setContentsMargins(26,show?14:10,26,show?14:10);
        progressSpacing->changeSize(0,show?10:12,QSizePolicy::Minimum,QSizePolicy::Fixed);
        body->invalidate();m_graph->setCompact(!show);if(geometryChanged)geometryChanged();
    });
    m_logModel=new FileLogModel(this);
    connect(m_logModel,&FileLogModel::snapshotChanged,this,&JobCard::refreshItemProgress);
    m_logTimer.setInterval(500);connect(&m_logTimer,&QTimer::timeout,this,&JobCard::refreshLog);
    connect(m_logButton,&QPushButton::toggled,this,[this](bool show){
        if(show)ensureLogPanel();
        m_logButton->setText(show?tr("Hide logs"):tr("Show logs"));
        if(m_logPanel)m_logPanel->setVisible(show);
        if(logVisibilityChanged)logVisibilityChanged();
        if(geometryChanged)geometryChanged();
    });
    m_logButton->setStyleSheet(QStringLiteral("background:transparent;color:%1;border:0;padding:4px 8px;").arg(textColor().name()));
}
namespace {
class LogHeightHandle final : public QWidget {
public:
    explicit LogHeightHandle(std::function<int()> height,std::function<void(int)> resize,QWidget *parent)
        :QWidget(parent),m_height(std::move(height)),m_resize(std::move(resize)) {
        setObjectName("logHeightHandle");setFixedHeight(6);setAutoFillBackground(true);setCursor(Qt::SizeVerCursor);setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(tr("Resize file log height"));setToolTip(tr("Drag to resize the log. Arrow keys resize; double-click resets."));
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.fillRect(rect(),palette().color(QPalette::Window));p.setPen(QPen(borderColor(),0));
        p.drawLine(width()/2-16,2,width()/2+16,2);p.drawLine(width()/2-16,4,width()/2+16,4);
        if(hasFocus()){p.setPen(QPen(textColor(),0,Qt::DotLine));p.drawRect(rect().adjusted(2,1,-3,-2));}
    }
    void mousePressEvent(QMouseEvent *e) override {if(e->button()==Qt::LeftButton){m_start=e->globalPosition().y();m_initial=m_height();m_dragging=true;grabMouse();e->accept();}}
    void mouseMoveEvent(QMouseEvent *e) override {if(m_dragging)m_resize(m_initial+qRound(e->globalPosition().y()-m_start));}
    void mouseReleaseEvent(QMouseEvent *e) override {if(e->button()==Qt::LeftButton&&m_dragging){m_dragging=false;releaseMouse();e->accept();}}
    void mouseDoubleClickEvent(QMouseEvent *e) override {if(e->button()==Qt::LeftButton){m_dragging=false;releaseMouse();m_resize(220);}}
    void keyPressEvent(QKeyEvent *e) override {if(e->key()==Qt::Key_Up)m_resize(m_height()-20);else if(e->key()==Qt::Key_Down)m_resize(m_height()+20);else if(e->key()==Qt::Key_Home)m_resize(160);else QWidget::keyPressEvent(e);}
private:
    std::function<int()> m_height;std::function<void(int)> m_resize;
    qreal m_start=0;int m_initial=0;bool m_dragging=false;
};
// The resize edge belongs to the black log pane. It is not a third layout row.
class ResizableLogPanel final : public FileLogPanel {
public:
    bool hasHeightForWidth()const override{return false;}
    ResizableLogPanel(std::function<int()> height,std::function<void(int)> resize,QWidget *parent=nullptr):FileLogPanel(parent){
        layout()->setContentsMargins(0,0,0,6);
        m_edge=new LogHeightHandle(std::move(height),std::move(resize),this);
        setMinimumHeight(160);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    }
protected:
    void resizeEvent(QResizeEvent *event)override{FileLogPanel::resizeEvent(event);m_edge->setGeometry(0,qMax(0,height()-6),width(),6);m_edge->raise();}
private:
    QWidget *m_edge;
};
}
JobCard::~JobCard(){delete m_logPanel;}
bool JobCard::logsVisible()const{return m_logButton->isChecked();}
void JobCard::ensureLogPanel(){
    if(m_logPanel)return;
    m_logPanel=new ResizableLogPanel([this]{return m_logPanel->height();},[this](int h){if(logResizeRequested)logResizeRequested(h);else setLogHeight(h);},this);
    static_cast<QVBoxLayout*>(layout())->addWidget(m_logPanel,1);
    m_logPanel->setOperation(property("operationToken").toString(),data["logPath"].toString(),data["logError"].toString(),m_logModel);
}
void JobCard::setLogHeight(int height){
    const auto available=screen()->availableGeometry();
    m_logHeight=qBound(160,height,qMax(160,available.height()-captionHeight-48));
    if(geometryChanged)geometryChanged();
}
void JobCard::setSeparator(bool visible){
    if(property("separator").toBool()==visible)return;
    setProperty("separator",visible);layout()->setContentsMargins(0,visible?9:0,0,0);update();
}
QJsonObject JobCard::logPresentation()const{
    return {{"token",property("operationToken").toString()},{"path",m_logModel->path()},{"rows",m_logModel->rowCount()},
        {"completedItems",m_logModel->completedCount()},{"cachedRows",m_logModel->cachedRows()},
        {"status",m_logModel->status()},{"visible",logsVisible()},{"height",m_logHeight},{"allocatedHeight",m_logPanel?m_logPanel->height():0}};
}
void JobCard::loggingFailure(const QString &path,const QString &message){if(m_logPanel)m_logPanel->failure(path,message);}
int JobCard::measureHeightForWidth(int width) {
    if(!m_error->isHidden()){
        const auto outer=layout()->contentsMargins();
        const auto inner=m_error->parentWidget()->layout()->contentsMargins();
        const int textWidth=qMax(1,width-outer.left()-outer.right()-inner.left()-inner.right());
        m_error->setFixedHeight(m_error->heightForWidth(textWidth));
    }
    // Actual child changes invalidate Qt's layout caches themselves. Doing so
    // while measuring posts another LayoutRequest and perpetually refits us.
    m_upper->layout()->activate();
    const int upper=m_upper->layout()->hasHeightForWidth()?m_upper->layout()->totalHeightForWidth(width):m_upper->layout()->sizeHint().height();
    m_upper->setFixedHeight(upper);
    return layout()->contentsMargins().top()+upper+(logsVisible()?m_logHeight:0);
}
void JobCard::fitToWidth(int width,int extraLogHeight){
    setFixedHeight(measureHeightForWidth(width)+(logsVisible()?qMax(0,extraLogHeight):0));
    layout()->activate();
}
void JobCard::refreshLog(){
    const QString path=data.value("logPath").toString();
    if(path.isEmpty()){m_logTimer.stop();if(!m_logModel->path().isEmpty())m_logModel->clear();return;}
    if(m_logModel->path()!=path||!m_logModel->hasCounts())m_logModel->open(path);
    else m_logModel->refresh();
}
void JobCard::refreshItemProgress(){
    const QString operation=cleanText(data.value("summary").toString());
    const QString name=QFileInfo(sourcePath(data.value("value1").toString())).fileName();
    const QString source=folderName(data.value("value1").toString(),name);
    const QString destination=folderName(data.value("value2").toString(),name);
    const bool logged=!data.value("logPath").toString().isEmpty()&&!m_logModel->operationOnly(),known=logged&&m_logModel->hasCounts();
    const qint64 total=known?m_logModel->itemCount():(logged?0:qMax<qint64>(0,data.value("totalFiles").toInteger()));
    const QString count=logged?(total==1?tr("1 item"):(total>1?tr("%1 items").arg(total):tr("items"))):
        (total==1?tr("1 file"):(total>1?tr("%1 files").arg(total):tr("files")));
    QString description=operation+" "+count;
    if(!source.isEmpty()) {
        description+=tr(" from ");m_description->setProperty("highlightStart1",description.size());
        m_description->setProperty("highlightLength1",source.size());description+=source;
    }
    if(!destination.isEmpty()) {
        description+=tr(" to ");m_description->setProperty("highlightStart2",description.size());
        m_description->setProperty("highlightLength2",destination.size());description+=destination;
    }
    m_description->setText(description);m_description->setToolTip(description);
    if(known){
        m_progress->setText(tr("%1 of %2 items completed").arg(m_logModel->completedCount()).arg(total)+
            (m_logModel->inventoryComplete()?QString():tr(" (known)")));
        m_progress->setToolTip(tr("Confirmed completed files, folders and links in the same recorded inventory as the log.")+"\n"+m_logModel->status());
    }else if(logged){
        m_progress->setText(tr("Calculating…"));m_progress->setToolTip(m_logModel->status());
    }else{
        // An uninstrumented publisher has only native file counters, which
        // may include the current file. Do not claim confirmed completions.
        const qint64 reported=qMax<qint64>(0,data.value("processedFiles").toInteger());
        m_progress->setText(total>0?tr("%1 of %2 files").arg(qMin(reported,total)).arg(total):
            (reported>0?tr("%1 files").arg(reported):tr("Calculating…")));
        m_progress->setToolTip(tr("Native file progress reported by the application; may include the current file. No detailed item inventory is available."));
    }
}
void JobCard::suspendReporting() {
    if(m_reportingSuspended||data["state"].toString()=="stopped")return;
    m_reportingSuspended=true;
    // Preserve accumulated time, estimator history and the graph. Suspend only
    // observation; a later native snapshot resumes these same objects.
    m_durationClock.observe(QStringLiteral("unknown"),m_clock.nsecsElapsed());
    auto suspended=data;suspended["state"]="unknown";
    m_metrics.observe(suspended,m_clock.elapsed()/1000.0);
    m_metricsTimer.stop();
    m_duration->setText(m_durationClock.text(m_clock.nsecsElapsed()));
}
void JobCard::updateData(const QJsonObject &d) {
    m_reportingSuspended=false;
    m_durationClock.observe(d["state"].toString(),m_clock.nsecsElapsed());
    data=d;
    const bool stopped=d["state"].toString()=="stopped", paused=d["state"].toString()=="paused";
    const QString operation=cleanText(d["summary"].toString());
    const QString name=QFileInfo(sourcePath(d["value1"].toString())).fileName();
    const QString path=d["logPath"].toString();
    const bool logDisabled = d.value("logDisabled").toBool() && path.isEmpty();
    if (logDisabled && m_logButton->isChecked()) m_logButton->setChecked(false);
    m_logButton->setVisible(!logDisabled);
    if(path!=m_logModel->path()||(!path.isEmpty()&&!m_logModel->hasCounts())||stopped)refreshLog();
    if(!path.isEmpty()&&isVisible()){if(!m_logTimer.isActive())m_logTimer.start();}
    else m_logTimer.stop();
    refreshItemProgress();
    if(m_logPanel)m_logPanel->setOperation(property("operationToken").toString(),path,d["logError"].toString(),m_logModel);
    m_pause->setGlyph(paused?GlyphButton::Play:GlyphButton::Pause);m_pause->setToolTip(paused?tr("Resume"):tr("Pause"));
    m_pause->setVisible(!stopped&&d["suspendable"].toBool());m_cancel->setVisible(stopped||d["killable"].toBool());m_cancel->setToolTip(stopped?tr("Dismiss"):tr("Cancel this operation"));
    m_cancel->setAccessibleName(stopped?tr("Dismiss operation"):tr("Cancel operation"));
    m_metrics.observe(d,m_clock.elapsed()/1000.0);
    if(!stopped&&!paused&&isVisible()) {if(!m_metricsTimer.isActive())m_metricsTimer.start();}
    else m_metricsTimer.stop();
    refreshMetrics();
    const QString itemCaption=operation.compare(QStringLiteral("Copying"),Qt::CaseInsensitive)==0?tr("Now copying:"):
        (operation.compare(QStringLiteral("Moving"),Qt::CaseInsensitive)==0?tr("Now moving:"):tr("Current item:"));
    m_itemCaption->setText(itemCaption);
    const QString itemName=name.isEmpty()?tr("—"):cleanText(name);
    m_file->setText(itemName);m_file->setToolTip(itemName);m_file->setAccessibleName(itemCaption+" "+itemName);
    const double totalBytes=d["totalBytes"].toDouble(),processedBytes=d["processedBytes"].toDouble();
    m_size->setText(totalBytes>0?tr("%1 of %2").arg(bytes(processedBytes),bytes(totalBytes)):
        (processedBytes>0?tr("%1 of unknown").arg(bytes(processedBytes)):tr("Calculating…")));
    const QString from=detailPath(d["value1"].toString(),name);
    const QString to=detailPath(d["value2"].toString().isEmpty()?d["destination"].toString():d["value2"].toString(),name);
    for(const auto &entry:{qMakePair(m_source,from),qMakePair(m_destination,to)}) {
        entry.first->setText(entry.second.isEmpty()?tr("—"):entry.second);entry.first->setToolTip(entry.second);
    }
    m_size->setToolTip(m_size->text());
    QString error=cleanText(d["body"].toString());
    if(d["error"].toInt()&&error.isEmpty())error=tr("The application reported error %1.").arg(d["error"].toInt());
    const bool errorVisible=stopped&&d["error"].toInt()!=0;
    const bool changed=m_error->isHidden()==errorVisible;
    m_error->setText(error);m_error->setVisible(errorVisible);
    if(changed&&geometryChanged)geometryChanged();
}
int JobCard::displayedPercent() const {
    if(data["state"].toString()=="stopped" && !data["error"].toInt())return 100;
    return qMin(99,qRound(m_graph->displayedFraction()*100));
}
void JobCard::refreshProgress() {
    QString text;
    const QString state=data["state"].toString();
    if(state=="stopped")text=data["error"].toInt()?tr("Operation stopped"):tr("Completed");
    else if(state=="paused")text=tr("Paused - %1% complete").arg(displayedPercent());
    else if(data["totalBytes"].toDouble()<=0 && data["processedBytes"].toDouble()<=0 && data["percentage"].toInt()==0)text=tr("Preparing…");
    else text=tr("%1% complete").arg(displayedPercent());
    const QString status=state=="stopped"?(data["error"].toInt()?tr("Stopped"):tr("Completed")):
        (state=="paused"?tr("Paused"):(text==tr("Preparing…")?tr("Preparing…"):tr("Complete")));
    m_ring->setProgress(m_graph->displayedFraction(),displayedPercent(),data,status);
    if(text!=m_percentage->text()) {
        m_percentage->setText(text);
        if(progressChanged)progressChanged();
    }
}
QJsonObject JobCard::presentation() const {
    const auto &history=m_graph->historySamples();
    QJsonObject result{{"reportingSuspended",m_reportingSuspended},
            {"historySamples",history.size()},
            {"historyStartFraction",history.isEmpty()?0:history.first().x()},
            {"historyStartSpeed",history.isEmpty()?0:history.first().y()},
            {"speed",m_graph->displayedSpeed()},{"labelSpeed",m_graph->displayedLabelSpeed()},
            {"speedAvailable",m_graph->hasMeasuredSpeed()},
            {"fraction",m_graph->displayedFraction()},{"scale",m_graph->displayedScale()},
            {"percentage",displayedPercent()},{"ringFraction",m_ring->displayedFraction()},
            {"ringPercentage",m_ring->displayedPercent()},{"remainingTimeText",tr("Time remaining: %1").arg(m_time->text())},
            {"durationMs",m_durationClock.milliseconds(m_clock.nsecsElapsed())},{"durationText",m_duration->text()},
            {"speedText",m_graph->speedText()},{"currentItemCaption",m_itemCaption->text()},{"currentItemName",m_file->text()},
            {"sizeText",m_size->text()},{"itemProgressText",m_progress->text()},
            {"sourceText",m_source->text()},{"destinationText",m_destination->text()}};
    result["itemCountSource"]=(data["logPath"].toString().isEmpty()||m_logModel->operationOnly())?"native":"log";
    if(m_logModel->hasCounts()&&!m_logModel->operationOnly()){result["totalItems"]=m_logModel->itemCount();result["completedItems"]=m_logModel->completedCount();}
    result["detailsVisible"]=m_details->isChecked();result["logs"]=logPresentation();
    return result;
}
void JobCard::refreshMetrics() {
    if(m_reportingSuspended)return;
    const QString duration=m_durationClock.text(m_clock.nsecsElapsed());
    if(m_duration->text()!=duration) {
        m_duration->setText(duration);
        m_duration->setToolTip(tr("%1 (hours:minutes:seconds, excluding pauses)").arg(duration));
    }
    const double now=m_clock.elapsed()/1000.0;
    m_metrics.advance(now);
    const auto speed=m_metrics.presentationSpeed();
    m_graph->updateData(data,speed.value_or(0),speed.has_value());
    const auto estimate=m_metrics.remainingSeconds();
    const QString state=data["state"].toString();
    const bool finishing=data["totalBytes"].toDouble()>0 && data["processedBytes"].toDouble()>=data["totalBytes"].toDouble();
    const int mode=state=="paused"?1:(state=="stopped"?2:(m_metrics.stalled()?3:(finishing?5:(estimate?4:0))));
    QString eta=tr("Estimating time…");
    if(mode==1)eta=tr("Paused");
    else if(mode==2)eta=tr("Finished");
    else if(mode==3)eta=tr("Waiting for progress…");
    else if(mode==5)eta=tr("Finishing…");
    else if(estimate) {
        const double quantum=*estimate>=120?15:(*estimate>=15?5:1);
        const auto seconds=static_cast<qint64>(qMin(315360000.0,std::ceil(*estimate/quantum)*quantum));
        if(seconds==1)eta=tr("About 1 second");
        else if(seconds<60)eta=tr("About %1 seconds").arg(seconds);
        else if(seconds<120)eta=tr("About 1 minute and %1 seconds").arg(seconds%60);
        else if(seconds<3600)eta=tr("About %1 minutes and %2 seconds").arg(seconds/60).arg(seconds%60);
        else eta=tr("About %1 hours and %2 minutes").arg(seconds/3600).arg(seconds/60%60);
    }
    m_time->setText(eta);m_time->setToolTip(eta);
}
void JobCard::paintEvent(QPaintEvent *){
    if(property("separator").toBool()){QPainter p(this);p.setPen(QPen(tone("winixcopy.separator",QPalette::Mid),0));p.drawLine(0,4,width(),4);}
}
bool JobCard::event(QEvent *event) {
    const bool handled=QWidget::event(event);
    if((event->type()==QEvent::ApplicationPaletteChange||event->type()==QEvent::PaletteChange)&&m_error) {
        const auto style=errorStyle();
        if(m_error->styleSheet()!=style)m_error->setStyleSheet(style);
        if(m_logButton)m_logButton->setStyleSheet(QStringLiteral("background:transparent;color:%1;border:0;padding:4px 8px;").arg(textColor().name()));
    }
    // Nested layout hints settle through posted LayoutRequest events. Fitting
    // only from the click callback can still read the expanded hint on Wayland.
    if(event->type()==QEvent::LayoutRequest&&geometryChanged)geometryChanged();
    return handled;
}
void JobCard::showEvent(QShowEvent *event){
    QWidget::showEvent(event);
    refreshLog();
    if(!data["logPath"].toString().isEmpty())m_logTimer.start();
    if(!m_reportingSuspended&&data["state"].toString()=="running")m_metricsTimer.start();
    refreshMetrics();
}
void JobCard::hideEvent(QHideEvent *event){
    m_logTimer.stop();m_metricsTimer.stop();
    QWidget::hideEvent(event);
}

