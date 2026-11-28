#include "colors.h"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "logview.h"
#include <QWheelEvent>
#include "logscrollbarstyle.h"
#include "operationlog.h"
#include "logoutbox.h"
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QSaveFile>
#include <QScrollBar>
#include <QShortcut>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>
#include <QPointer>
#include <limits>
#include <QPainter>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QMouseEvent>
#include <QHeaderView>
#include <QStandardItemModel>
#include <QHelpEvent>
#include <QToolTip>
#include <algorithm>
#include <cmath>

// Keep the previous 12-pixel panel margin plus 8-pixel text inset, without
// moving either scrollbar away from the panel's right or bottom edge.
static constexpr int logTextInset=20;
static constexpr int logCellPadding=8;
static constexpr int logHeaderOrigin=logTextInset-logCellPadding;
static QPalette logPalette(){
    QPalette colors=qApp->palette();
    colors.setColor(QPalette::Window,WinixExplorer::Colors::color("winixcopy.log",qApp->palette(),QPalette::Base));
    colors.setColor(QPalette::Base,colors.color(QPalette::Window));
    colors.setColor(QPalette::WindowText,WinixExplorer::Colors::color("winixcopy.text",qApp->palette(),QPalette::Text));
    return colors;
}
static QString instant(const QVariant &value){return value.isNull()?QString():QDateTime::fromMSecsSinceEpoch(value.toLongLong()).toString("dd-MM-yyyy HH:mm:ss");}
static QString shownPath(const QVariant &value){const QUrl url(value.toString());return url.isLocalFile()?url.toLocalFile():url.toDisplayString();}
static const char *fields="id,updated,operation,name,size,state,detail,source,destination,kind,started,finished,error";
static const char *resultFields="seq AS id,updated,operation,name,size,state,detail,source,destination,kind,started,finished,error";
FileLogModel::FileLogModel(QObject*p):QAbstractTableModel(p){}
FileLogModel::~FileLogModel(){close();}
void FileLogModel::close(){m_pages.clear();m_headerState.clear();m_manualColumns.clear();if(m_db.isValid()){m_db.close();m_db=LogReadDatabase();}}
void FileLogModel::clear(){beginResetModel();close();m_path.clear();m_status.clear();m_count=0;m_revision=-1;m_total=m_completed=m_results=0;m_hasScopeColumn=m_operationOnly=m_hasCompletedColumn=m_inventoryComplete=m_hasWarning=m_resultLog=m_hasFailedColumn=false;endResetModel();Q_EMIT snapshotChanged();}
int FileLogModel::idDigits()const{return m_resultLog?qMax(4,int(QString::number(qMax<qint64>(1,m_results)).size())):int(QString::number(qMax<qint64>(1,m_total)).size());}
static QString oneLine(QString text){return text.replace('\\',"\\\\").replace('\n',"\\n").replace('\r',"\\r").replace('\t',"\\t");}
static QString statusField(const QVariant &operation,const QVariant &state){return oneLine(QString("[%1 %2]").arg(operation.toString().toUpper(),state.toString().toUpper()));}
// Share the complete name/location projection between display and export.
static QString location(const QVariant &value){
    if(value.toString().isEmpty())return QStringLiteral("Unknown");
    const QUrl url(value.toString());
    if(url.scheme()=="winixcopy-job")return QStringLiteral("—");
    return shownPath(url.adjusted(QUrl::StripTrailingSlash).adjusted(QUrl::RemoveFilename).toString());
}
static QStringList itemFields(const QVariant &label,const QVariant &from,const QVariant &to,const QVariant &kind,const QVariant &operation){
    const QUrl source(from.toString()),destination(to.toString());
    QString name=label.toString();
    if(name.isEmpty())name=source.fileName(QUrl::FullyDecoded);
    if(name.isEmpty())name=QStringLiteral("—");
    const QString targetName=destination.fileName(QUrl::FullyDecoded);
    if(kind.toString()=="Operation"){}
    else if(source.scheme()=="trash"&&!targetName.isEmpty())name=targetName;
    else if(destination.scheme()!="trash"&&!targetName.isEmpty()&&targetName!=name)name+=" → "+targetName;
    const bool noDestination=operation.toString()=="Delete"||operation.toString()=="Empty trash";
    QStringList result{name,kind.toString()=="Operation"?(from.toString().isEmpty()?QStringLiteral("Unknown"):shownPath(from)):location(from),
        noDestination?QStringLiteral("—"):(kind.toString()=="Operation"?(to.toString().isEmpty()?QStringLiteral("Unknown"):shownPath(to)):location(to))};
    for(auto &field:result)field=oneLine(field);
    return result;
}
static QStringList recordFields(const QVariantList &r,int digits){
    const auto item=itemFields(r[3],r[7],r[8],r[9],r[2]);
    QString detail=r[6].toString();
    if(r[12].toInt())detail+=QString("%1[error %2]").arg(detail.isEmpty()?QString():QStringLiteral("; ")).arg(r[12].toInt());
    QString size=r[9].toString()=="Directory"?QStringLiteral("(directory)"):
        (r[4].toLongLong()>=0?QLocale().formattedDataSize(r[4].toLongLong()):QStringLiteral("—"));
    QStringList result{
        "#"+r[0].toString().rightJustified(digits,'0'),instant(r[1]),
        statusField(r[2],r[5]),
        item[0],item[1],item[2],size,
        detail.isEmpty()?QStringLiteral("—"):detail};
    for(int i:{0,1,6,7})result[i]=oneLine(result[i]);
    return result;
}
static QString recordText(const QVariantList &r,int digits){return recordFields(r,digits).join("  |  ");}
QStringList FileLogModel::textFields(int row)const{
    if(row<0||row>=m_count)return {};
    data(index(row,0));
    const auto &page=m_pages[row/128];
    return row%128<page.size()?recordFields(page[row%128],idDigits()):QStringList();
}
QString FileLogModel::textLine(int row,int)const{return textFields(row).join("  |  ");}
bool FileLogModel::open(const QString&path){
    beginResetModel();close();m_count=0;m_revision=-1;m_total=m_completed=m_results=0;m_hasScopeColumn=m_operationOnly=m_hasCompletedColumn=m_inventoryComplete=m_hasWarning=m_resultLog=m_hasFailedColumn=false;m_path=path;m_status.clear();
    m_db=LogReadDatabase();m_db.setDatabaseName(path);m_db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=100");
    const bool ok=m_db.open();
    m_hasWarning=!ok;
    if(ok){LogReadQuery columns(m_db);if(columns.exec("PRAGMA table_info(meta)"))while(columns.next()){if(columns.value(1).toString()=="completed")m_hasCompletedColumn=true;if(columns.value(1).toString()=="scope")m_hasScopeColumn=true;if(columns.value(1).toString()=="result_count")m_resultLog=true;if(columns.value(1).toString()=="failed")m_hasFailedColumn=true;}columns.finish();if(m_resultLog&&columns.exec("SELECT version FROM meta WHERE id=1")&&columns.next())m_resultLog=columns.value(0).toInt()>=7;}
    else m_status=tr("Cannot read log: %1").arg(m_db.lastError().text());
    endResetModel();
    if(ok)refresh();else Q_EMIT snapshotChanged();
    return ok;
}
bool FileLogModel::refresh(){
    if(m_path.isEmpty())return false;
    if(!m_db.isOpen()&&!m_db.open()){
        if(!m_path.isEmpty()){const auto warning=tr("Incomplete log: %1").arg(m_db.lastError().text());const bool changed=!m_hasWarning||m_status!=warning;m_hasWarning=true;m_status=warning;if(changed)Q_EMIT snapshotChanged();}
        return false;
    }
    if(m_revision<0){
        // The first open may precede schema creation when a log volume is full
        // or offline. Discover the recovered schema before exposing any rows.
        LogReadQuery columns(m_db);
        if(columns.exec("PRAGMA table_info(meta)"))while(columns.next()){
            const auto name=columns.value(1).toString();
            if(name=="completed")m_hasCompletedColumn=true;
            if(name=="scope")m_hasScopeColumn=true;
            if(name=="result_count")m_resultLog=true;
            if(name=="failed")m_hasFailedColumn=true;
        }
        columns.finish();
        if(m_resultLog&&columns.exec("SELECT version FROM meta WHERE id=1")&&columns.next())m_resultLog=columns.value(0).toInt()>=7;
    }
    // A single committed snapshot supplies the card and the log view. Legacy
    // writers have no cached completion count; scan only on a new revision.
    if(!m_db.transaction()){m_hasWarning=true;m_status=tr("Incomplete log: %1").arg(m_db.lastError().text());Q_EMIT snapshotChanged();return false;}
    LogReadQuery q(m_db);
    if(!q.exec(QString("SELECT count,revision,active,complete,inventory_complete,error,message,pid,%1,%2,%3,%4 FROM meta WHERE id=1").arg(m_hasCompletedColumn?"completed":"NULL",m_hasScopeColumn?"scope":"'items'",m_resultLog?"result_count":"0",m_hasFailedColumn?"failed":"0"))||!q.next()){
        m_hasWarning=true;m_status=tr("Log is not available or is incomplete: %1").arg(q.lastError().text());q.finish();m_db.rollback();Q_EMIT snapshotChanged();return false;
    }
    m_operationOnly=q.value(9).toString()=="operation";
    const bool active=q.value(2).toBool(),complete=q.value(3).toBool(),inventory=q.value(4).toBool();
    const auto rows=q.value(0).toLongLong(),revision=q.value(1).toLongLong();
    const int error=q.value(5).toInt();const QString message=q.value(6).toString(),oldStatus=m_status;
    qint64 completed=m_hasCompletedColumn?q.value(8).toLongLong():m_completed;
    const qint64 results=q.value(10).toLongLong();
    const qint64 failed=q.value(11).toLongLong();
    q.finish();
    if(!m_hasCompletedColumn&&revision!=m_revision){
        if(!q.exec("SELECT COUNT(*) FROM items WHERE state='Completed'")||!q.next()){q.finish();m_db.rollback();return false;}
        completed=q.value(0).toLongLong();q.finish();
    }
    qint64 visibleRows=m_resultLog?results:m_count;
    if(!m_resultLog&&revision!=m_revision){
        // The writer reserves priority 0 for Pending. Use the existing display
        // index to hide those rows without changing the inventory or export.
        if(!q.exec("SELECT COUNT(*) FROM items WHERE priority>0")||!q.next()){q.finish();m_db.rollback();return false;}
        visibleRows=q.value(0).toLongLong();q.finish();
    }
    if(!m_db.commit()){m_db.rollback();return false;}
    const bool resultRowsChanged=!m_resultLog||m_results!=results;
    m_total=rows;m_completed=completed;m_results=results;m_inventoryComplete=inventory;
    const bool recording=active&&WinixCopyLog::isRecording(m_path);
    m_hasWarning=(active?!recording:!complete)||error!=0||!inventory||failed>0;
    if(active){
        m_status=recording?tr("Recording — %L1 items (%L2 completed)").arg(rows).arg(completed):tr("Incomplete log — recording ended without a confirmed result; %L1 items recorded").arg(rows);
    }else if(complete)m_status=error?tr("Operation stopped — %L1 items recorded").arg(rows):tr("Completed — %L1 items recorded").arg(rows);
    else m_status=tr("Incomplete log — %L1 items recorded").arg(rows);
    if(m_operationOnly)m_status=tr("Operation log — per-file events are not supplied by this publisher; ")+m_status;
    if(!inventory)m_status+=tr("; source inventory incomplete");
    if(!message.isEmpty())m_status+=" — "+message;
    if(m_resultLog)m_status+=tr("; %L1 result records").arg(results);
    else m_status=tr("Legacy item-state log — ")+m_status;
    if(failed)m_status+=tr("; %L1 failed items").arg(failed);
    if(m_revision==revision){if(m_status!=oldStatus)Q_EMIT snapshotChanged();return false;}
    // Inventory/progress-only commits cannot invalidate immutable result pages.
    if(!resultRowsChanged){m_revision=revision;Q_EMIT snapshotChanged();return true;}
    beginResetModel();m_revision=revision;m_count=int(qMin<qint64>(visibleRows,std::numeric_limits<int>::max()));m_pages.clear();endResetModel();Q_EMIT snapshotChanged();return true;
}
int FileLogModel::rowCount(const QModelIndex&p)const{return p.isValid()?0:m_count;}
int FileLogModel::columnCount(const QModelIndex&p)const{return p.isValid()?0:Columns;}
int FileLogModel::cachedRows()const{int count=0;for(const auto&p:m_pages)count+=p.size();return count;}
QVariant FileLogModel::headerData(int section,Qt::Orientation orientation,int role)const{
    if(role!=Qt::DisplayRole)return {};
    if(orientation==Qt::Vertical)return section+1;
    static const char*names[]{"#","Updated","Operation","Name","Size","Status","Details","Source","Destination","Type","Started","Finished","Duration","Error code"};
    return section>=0&&section<Columns?tr(names[section]):QVariant();
}
QVariant FileLogModel::data(const QModelIndex&idx,int role)const{
    if(!idx.isValid()||idx.row()>=m_count)return {};
    if(role==Qt::TextAlignmentRole)return int(Qt::AlignVCenter|((idx.column()==Number||idx.column()==Size||idx.column()==Duration||idx.column()==Error)?Qt::AlignRight:Qt::AlignLeft));
    if(role!=Qt::DisplayRole&&role!=Qt::ToolTipRole)return {};
    constexpr int pageSize=128;
    const int page=idx.row()/pageSize;
    if(!m_pages.contains(page)){
        LogReadQuery q(m_db);q.setForwardOnly(true);
        if(m_resultLog){
            // A committed result sequence is immutable. Pin page bounds to the
            // refresh snapshot so a concurrent append cannot shift later pages.
            const qint64 upper=m_results-qint64(page)*pageSize;
            q.prepare(QString("SELECT %1 FROM results WHERE seq<=? AND seq>? ORDER BY seq DESC").arg(resultFields));q.addBindValue(upper);q.addBindValue(qMax<qint64>(0,upper-pageSize));
        }else{
            q.prepare(QString("SELECT %1 FROM items WHERE priority>0 ORDER BY priority DESC,activity DESC,id DESC LIMIT ? OFFSET ?").arg(fields));q.addBindValue(pageSize);q.addBindValue(page*pageSize);
        }
        QVector<QVariantList> rows;
        if(q.exec())while(q.next()){QVariantList row;for(int i=0;i<13;++i)row.append(q.value(i));rows.append(row);}
        if(m_pages.size()>=4)m_pages.erase(m_pages.begin());
        m_pages.insert(page,rows);
    }
    const auto &rows=m_pages[page];const int at=idx.row()%pageSize;if(at>=rows.size())return {};
    const auto &r=rows[at];
    switch(idx.column()){
    case Number:return r[0];case Time:return instant(r[1]);case Operation:return tr(qPrintable(r[2].toString()));case Name:return r[3];
    case Size:return r[4].toLongLong()<0||r[9].toString()=="Directory"?QString():QLocale().formattedDataSize(r[4].toLongLong());
    case State:return tr(qPrintable(r[5].toString()));case Details:return r[6];case Source:return shownPath(r[7]);case Destination:return shownPath(r[8]);case Kind:return tr(qPrintable(r[9].toString()));
    case Started:return instant(r[10]);case Finished:return instant(r[11]);
    case Duration:return r[10].isNull()||r[11].isNull()?QString():QString::number(qMax<qint64>(0,r[11].toLongLong()-r[10].toLongLong()))+" ms";
    case Error:return r[12].toInt()?r[12]:QVariant();
    default:return {};
    }
}

// QHeaderView supplies native resize handles and section dragging; the body
// remains virtualized and never allocates one view/widget per log record.
class LogHeader : public QHeaderView {
public:
    explicit LogHeader(QWidget *parent):QHeaderView(Qt::Horizontal,parent){
        setFrameShape(QFrame::NoFrame);setSectionsMovable(true);setFirstSectionMovable(true);
        setSectionResizeMode(QHeaderView::Interactive);setStretchLastSection(false);
        setMinimumSectionSize(1);setHighlightSections(false);setSectionsClickable(false);
        setSortIndicatorShown(false);setDefaultAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        setAutoFillBackground(true);viewport()->setAutoFillBackground(true);
    }
protected:
    void paintSection(QPainter *painter,const QRect &rect,int logical)const override{
        if(!rect.isValid())return;
        const auto colors=palette();
        painter->save();painter->fillRect(rect,colors.color(QPalette::Window));
        if(visualIndex(logical)>0){
            // A cosmetic, unantialiased pen stays one device pixel at fractional scales.
            painter->setRenderHint(QPainter::Antialiasing,false);
            painter->setPen(QPen(colors.color(QPalette::WindowText),0));
            painter->drawLine(rect.left(),rect.top()+4,rect.left(),rect.bottom()-4);
        }
        painter->setFont(font());painter->setPen(colors.color(QPalette::WindowText));
        const auto text=model()->headerData(logical,Qt::Horizontal).toString();
        const QRect content=rect.adjusted(logCellPadding,0,-logCellPadding,0);
        painter->drawText(content,Qt::AlignLeft|Qt::AlignVCenter|Qt::TextSingleLine,fontMetrics().elidedText(text,Qt::ElideRight,content.width()));
        painter->restore();
    }
};
LogTextView::LogTextView(FileLogModel *model,QWidget *parent):QAbstractScrollArea(parent),m_model(model){
    setObjectName("fileLogText");setFrameShape(QFrame::NoFrame);setFocusPolicy(Qt::StrongFocus);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));viewport()->setAutoFillBackground(false);
    setLayoutDirection(Qt::LeftToRight);setAutoFillBackground(true);
    m_header=new LogHeader(this);m_header->setObjectName("fileLogHeader");m_header->setFont(font());
    auto *headings=new QStandardItemModel(0,8,m_header);
    const QStringList labels{tr("ID"),tr("Updated"),tr("Status"),tr("Name"),tr("Source"),tr("Destination"),tr("Size"),tr("Details")};
    headings->setHorizontalHeaderLabels(labels);
    for(int i=0;i<labels.size();++i)headings->setHeaderData(i,Qt::Horizontal,labels[i],Qt::ToolTipRole);
    m_header->setModel(headings);
    if(auto *style=createLogScrollBarStyle(this))for(auto *bar:{verticalScrollBar(),horizontalScrollBar()})bar->setStyle(style);
    for(auto *bar:{verticalScrollBar(),horizontalScrollBar()}){
        bar->setAutoFillBackground(false);bar->setAttribute(Qt::WA_OpaquePaintEvent,false);
        bar->parentWidget()->setAutoFillBackground(false);
    }
    auto *corner=new QWidget(this);corner->setAutoFillBackground(true);setCornerWidget(corner);
    updateColors();setModel(model);qApp->installEventFilter(this);
    connect(verticalScrollBar(),&QScrollBar::valueChanged,viewport(),qOverload<>(&QWidget::update));
    connect(horizontalScrollBar(),&QScrollBar::valueChanged,this,[this]{updateHeader();viewport()->update();});
    connect(m_header,&QHeaderView::sectionResized,this,[this](int logical,int,int size){
        if(m_applyingHeader)return;
        m_applyingHeader=true;m_header->resizeSection(logical,qMax(size,minimumColumnWidth(logical)));m_applyingHeader=false;
        m_model->m_manualColumns.insert(logical);rememberHeader();updateRange();viewport()->update();
    });
    connect(m_header,&QHeaderView::sectionMoved,this,[this](int,int,int){if(!m_applyingHeader){rememberHeader();viewport()->update();}});
    connect(m_header,&QHeaderView::sectionHandleDoubleClicked,this,[this](int logical){
        // Apply after QHeaderView's own double-click handling has completed.
        const QPointer<FileLogModel> operation(m_model);
        QTimer::singleShot(0,this,[this,logical,operation]{if(operation&&m_model==operation){m_model->m_manualColumns.remove(logical);applyColumnWidths();updateRange();viewport()->update();}});
    });
}
void LogTextView::setModel(FileLogModel *model){
    if(m_model)disconnect(m_model,nullptr,this,nullptr);
    m_model=model;
    connect(model,&QAbstractItemModel::modelAboutToBeReset,this,[this]{
        m_preserveResults=m_model->resultLog()&&m_headerPath==m_model->path();
        m_previousRows=m_model->rowCount();m_previousOffset=scrollOffset();
    });
    connect(model,&QAbstractItemModel::modelReset,this,[this]{
        const bool same=m_headerPath==m_model->path();
        if(!same){m_headerPath=m_model->path();restoreHeader();}
        const int added=m_model->rowCount()-m_previousRows;
        if(same&&m_preserveResults&&added>=0){
            if(m_anchor>=0)m_anchor+=added;
            if(m_selected>=0)m_selected+=added;
        }
        updateRange();
        if(same&&m_preserveResults&&added>0&&m_previousOffset>0)
            verticalScrollBar()->setValue(int((m_previousOffset+qint64(added)*m_lineHeight)/m_scrollScale));
        viewport()->update();
    });
    m_headerPath=m_model->path();restoreHeader();resetView();
}
void LogTextView::resetView(){m_anchor=m_selected=-1;verticalScrollBar()->setValue(0);horizontalScrollBar()->setValue(0);updateRange();viewport()->update();}
QVector<int> LogTextView::columnWidths()const{
    const qreal unit=QFontMetricsF(font()).horizontalAdvance('M');
    auto width=[unit](int characters){return int(std::ceil(unit*characters))+2*logCellPadding;};
    const int timestamp=int(std::ceil(QFontMetricsF(font()).horizontalAdvance(QStringLiteral("00-00-0000 00:00:00"))))+2*logCellPadding;
    return {width(qMax(4,m_model->idDigits()+1)),timestamp,width(16),width(40),width(40),width(40),width(14),width(40)};
}
int LogTextView::minimumColumnWidth(int column)const{
    return int(std::ceil(QFontMetricsF(font()).horizontalAdvance(m_header->model()->headerData(column,Qt::Horizontal).toString())))+2*logCellPadding;
}
void LogTextView::rememberHeader(){if(m_model)m_model->m_headerState=m_header->saveState();}
void LogTextView::restoreHeader(){
    m_applyingHeader=true;
    if(!m_model->m_headerState.isEmpty())m_header->restoreState(m_model->m_headerState);
    else for(int logical=0;logical<m_header->count();++logical)m_header->moveSection(m_header->visualIndex(logical),logical);
    m_applyingHeader=false;applyColumnWidths();
}
void LogTextView::applyColumnWidths(){
    if(!m_header)return;
    m_applyingHeader=true;const auto defaults=columnWidths();
    for(int logical=0;logical<defaults.size();++logical){
        const int width=m_model->m_manualColumns.contains(logical)?m_header->sectionSize(logical):defaults[logical];
        m_header->resizeSection(logical,qMax(width,minimumColumnWidth(logical)));
    }
    m_applyingHeader=false;rememberHeader();
}
qint64 LogTextView::rowOffset(int row)const{return qint64(row)*m_lineHeight;}
qint64 LogTextView::scrollOffset()const{return qRound64(verticalScrollBar()->value()*m_scrollScale);}
int LogTextView::rowAtOffset(qint64 offset)const{return int(std::clamp(offset/m_lineHeight,qint64(0),qint64(qMax(0,m_model->rowCount()-1))));}
void LogTextView::updateRange(){
    m_lineHeight=fontMetrics().height()+4;
    const int headerHeight=m_lineHeight+6;
    if(viewportMargins().top()!=headerHeight)setViewportMargins(0,headerHeight,0,0);
    updateHeader();
    const qint64 extent=qMax<qint64>(0,rowOffset(m_model->rowCount())-viewport()->height());
    const qint64 offset=scrollOffset();m_scrollScale=qMax(1.0,double(extent)/double(std::numeric_limits<int>::max()-1));
    verticalScrollBar()->setRange(0,int(std::ceil(extent/m_scrollScale)));verticalScrollBar()->setPageStep(qMax(1,int(viewport()->height()/m_scrollScale)));
    verticalScrollBar()->setSingleStep(qMax(1,int(m_lineHeight/m_scrollScale)));verticalScrollBar()->setValue(int(offset/m_scrollScale));
    applyColumnWidths();
    horizontalScrollBar()->setRange(0,qMax(0,m_header->length()-viewport()->width()+logHeaderOrigin));horizontalScrollBar()->setPageStep(viewport()->width());
    horizontalScrollBar()->setSingleStep(qMax(1,fontMetrics().horizontalAdvance('M')));updateHeader();
}
void LogTextView::updateHeader(){
    m_header->setFont(font());
    m_header->setGeometry(viewport()->x()+logHeaderOrigin,0,qMax(0,viewport()->width()-logHeaderOrigin),viewportMargins().top());
    m_header->setOffset(horizontalScrollBar()->value());
}
void LogTextView::updateColors(){
    m_applicationPalette=qApp->palette();m_applicationDark=WinixExplorer::Colors::dark();
    QPalette colors=logPalette();
    setPalette(colors);
    // Breeze's thumb colors use the application's palette, as in Experience.
    // The bars do not fill their tracks; the log background shows through.
    for(auto *bar:{verticalScrollBar(),horizontalScrollBar()})bar->setPalette(qApp->palette());
    auto headerColors=colors;headerColors.setColor(QPalette::WindowText,WinixExplorer::Colors::color("winixcopy.logHeader",qApp->palette(),QPalette::ButtonText));
    headerColors.setColor(QPalette::Button,colors.color(QPalette::Window));
    m_header->setPalette(headerColors);m_header->viewport()->update();
}
void LogTextView::paintEvent(QPaintEvent *){
    QPainter p(viewport());p.fillRect(viewport()->rect(),palette().color(QPalette::Window));p.setFont(font());
    const qint64 offset=scrollOffset();const int first=rowAtOffset(offset);int y=int(rowOffset(first)-offset);
    for(int row=first;row<m_model->rowCount()&&y<viewport()->height();++row){
        const auto values=m_model->textFields(row);const bool selected=m_anchor>=0&&row>=qMin(m_anchor,m_selected)&&row<=qMax(m_anchor,m_selected);
        if(selected)p.fillRect(0,y,viewport()->width(),m_lineHeight,palette().highlight());
        p.setPen(selected?palette().color(QPalette::HighlightedText):palette().color(QPalette::WindowText));
        for(int logical=0;logical<values.size();++logical){
            const int x=logHeaderOrigin+m_header->sectionViewportPosition(logical),width=m_header->sectionSize(logical);
            const QRect cell(x,y,width,m_lineHeight);if(!cell.intersects(viewport()->rect()))continue;
            const QRect text=cell.adjusted(logCellPadding,0,-logCellPadding,0);
            const auto elide=logical>=3&&logical<=5?Qt::ElideMiddle:Qt::ElideRight;
            p.save();p.setClipRect(cell);p.drawText(text,Qt::AlignLeft|Qt::AlignVCenter|Qt::TextSingleLine,fontMetrics().elidedText(values[logical],elide,text.width()));p.restore();
        }
        y+=m_lineHeight;
    }
}
void LogTextView::resizeEvent(QResizeEvent *e){QAbstractScrollArea::resizeEvent(e);updateRange();}
void LogTextView::changeEvent(QEvent *e){
    QAbstractScrollArea::changeEvent(e);
    if(e->type()==QEvent::FontChange&&m_header){restoreHeader();updateRange();}
    viewport()->update();
}
bool LogTextView::eventFilter(QObject *object,QEvent *event){
    // Explicit widget palettes can suppress application palette notifications.
    // Recheck on our own paint surfaces as well, before any painter is active.
    const bool painting=event->type()==QEvent::Paint&&(object==viewport()||(m_header&&object==m_header->viewport()));
    if((painting||event->type()==QEvent::ApplicationPaletteChange||event->type()==QEvent::PaletteChange)&&(m_applicationPalette!=qApp->palette()||m_applicationDark!=WinixExplorer::Colors::dark()))updateColors();
    return QAbstractScrollArea::eventFilter(object,event);
}
bool LogTextView::viewportEvent(QEvent *event){
    if(event->type()==QEvent::ToolTip){
        auto *help=static_cast<QHelpEvent*>(event);const int row=rowAt(help->pos().y()),logical=m_header->logicalIndexAt(help->pos().x()-logHeaderOrigin);
        if(row>=0&&logical>=0){const auto values=m_model->textFields(row);if(logical<values.size())QToolTip::showText(help->globalPos(),"<qt>"+values[logical].toHtmlEscaped()+"</qt>",viewport());}
        else QToolTip::hideText();
        return true;
    }
    return QAbstractScrollArea::viewportEvent(event);
}
int LogTextView::rowAt(int y)const{
    const qint64 offset=scrollOffset()+y;
    return y<0||offset>=rowOffset(m_model->rowCount())?-1:rowAtOffset(offset);
}
void LogTextView::mousePressEvent(QMouseEvent *event){
    if(event->button()==Qt::LeftButton){m_selected=rowAt(event->position().y());if(!(event->modifiers()&Qt::ShiftModifier)||m_anchor<0)m_anchor=m_selected;setFocus();viewport()->update();}
    else QAbstractScrollArea::mousePressEvent(event);
}
void LogTextView::mouseMoveEvent(QMouseEvent *event){
    if(event->buttons()&Qt::LeftButton){const int row=rowAt(event->position().y());if(row>=0)m_selected=row;viewport()->update();}
    else QAbstractScrollArea::mouseMoveEvent(event);
}
void LogTextView::copySelection(){
    if(m_anchor<0)return;
    QString text;for(int row=qMin(m_anchor,m_selected);row<=qMax(m_anchor,m_selected)&&row<m_model->rowCount();++row)text+=m_model->textLine(row)+'\n';
    QApplication::clipboard()->setText(text);
}
void LogTextView::wheelEvent(QWheelEvent *event){
    const auto angle=event->angleDelta(),pixel=event->pixelDelta();
    const int dy=pixel.isNull()?angle.y():pixel.y();
    const bool horizontal=event->modifiers().testFlag(Qt::ShiftModifier)||std::abs(angle.x())>std::abs(angle.y())||std::abs(pixel.x())>std::abs(pixel.y());
    auto *bar=verticalScrollBar();
    if(!horizontal&&((dy>0&&bar->value()==bar->minimum())||(dy<0&&bar->value()==bar->maximum()))){
        for(auto *parent=parentWidget();parent;parent=parent->parentWidget())if(auto *area=qobject_cast<QAbstractScrollArea*>(parent)){
            QWheelEvent forwarded(area->viewport()->mapFromGlobal(event->globalPosition().toPoint()),event->globalPosition(),pixel,angle,event->buttons(),event->modifiers(),event->phase(),event->inverted());
            forwarded.ignore();QApplication::sendEvent(area->viewport(),&forwarded);
            event->setAccepted(forwarded.isAccepted());return;
        }
    }
    QAbstractScrollArea::wheelEvent(event);
}
void LogTextView::keyPressEvent(QKeyEvent *e){
    if(e->matches(QKeySequence::Copy)){copySelection();return;}
    auto *bar=verticalScrollBar();
    if(e->key()==Qt::Key_Home)bar->setValue(0);
    else if(e->key()==Qt::Key_End)bar->setValue(bar->maximum());
    else if(e->key()==Qt::Key_PageDown)bar->setValue(bar->value()+bar->pageStep());
    else if(e->key()==Qt::Key_PageUp)bar->setValue(bar->value()-bar->pageStep());
    else if(e->key()==Qt::Key_Down)bar->setValue(bar->value()+bar->singleStep());
    else if(e->key()==Qt::Key_Up)bar->setValue(bar->value()-bar->singleStep());
    else QAbstractScrollArea::keyPressEvent(e);
}
FileLogPanel::FileLogPanel(QWidget*p):QWidget(p){
    setObjectName("fileLogPanel");setMinimumHeight(120);
    setPalette(logPalette());setAutoFillBackground(true);
    qApp->installEventFilter(this);
    auto *layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(0);
    m_status=new QLabel;m_status->setTextFormat(Qt::PlainText);m_status->setWordWrap(true);m_status->setObjectName("logStatus");layout->addWidget(m_status);
    m_status->setContentsMargins(logTextInset,0,0,0);m_status->hide();
    m_ownedModel=m_model=new FileLogModel(this);m_text=new LogTextView(m_model);layout->addWidget(m_text,1);
    connect(m_model,&FileLogModel::snapshotChanged,this,&FileLogPanel::updateStatus);
    m_text->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_text,&QWidget::customContextMenuRequested,this,[this](QPoint point){QMenu menu;menu.addAction(tr("Copy selected lines"),m_text,&LogTextView::copySelection);auto *save=menu.addAction(tr("Save log as text…"),this,[this]{exportLog();});save->setEnabled(!m_model->path().isEmpty()&&!m_exporting);menu.exec(m_text->mapToGlobal(point));});
    auto *save=new QShortcut(QKeySequence::Save,m_text);connect(save,&QShortcut::activated,this,[this]{exportLog();});
    // This timer only redraws committed records. The source logger receives
    // every KIO file event independently, including while the view is hidden.
    m_timer.setInterval(500);connect(&m_timer,&QTimer::timeout,this,[this]{if(isVisible())refresh();});m_timer.start();refresh();
}
bool FileLogPanel::eventFilter(QObject *object,QEvent *event){
    if((event->type()==QEvent::ApplicationPaletteChange||event->type()==QEvent::PaletteChange)&&palette()!=logPalette())setPalette(logPalette());
    return QWidget::eventFilter(object,event);
}
void FileLogPanel::setOperation(const QString &token,const QString &path,const QString &error,FileLogModel *model){
    auto *next=model?model:m_ownedModel;
    if(token==m_token&&path==m_requestedPath&&error.isEmpty()&&next==m_model)return;
    if(next!=m_model){disconnect(m_model,nullptr,this,nullptr);m_model=next;m_text->setModel(next);connect(next,&FileLogModel::snapshotChanged,this,&FileLogPanel::updateStatus);}
    if(token!=m_token||path!=m_requestedPath){if(m_model==m_ownedModel)m_model->clear();m_text->resetView();m_failureMessage.clear();m_failurePath.clear();m_token=token;m_requestedPath=path;}
    if(!error.isEmpty()){m_failurePath=path;m_failureMessage=error;}
    refresh();
}
void FileLogPanel::refresh(){
    if(m_model==m_ownedModel){
        if(!m_requestedPath.isEmpty()&&m_model->path()!=m_requestedPath)m_model->open(m_requestedPath);
        m_model->refresh();
    }
    updateStatus();
}
void FileLogPanel::updateStatus(){
    QString status=m_token.isEmpty()?tr("No file operation selected."):(m_requestedPath.isEmpty()?tr("Waiting for this operation's file log…"):m_model->status());
    const auto delivery=m_requestedPath.isEmpty()?QJsonObject():WinixCopyLog::Recovery::status(m_requestedPath);
    const auto uncertain=delivery.value("unconfirmed").toString().toLongLong();
    const auto error=delivery.value("error").toString();
    const bool retained=delivery.value("retained").toBool();
    const bool localFailure=delivery.value("local_failure").toBool();
    const bool localPending=delivery.value("local_pending").toBool();
    const bool unknown=retained&&!delivery.value("count_known").toBool();
    // Delivery status supersedes a past D-Bus warning once saving recovers.
    if(delivery.contains("confirmed_ticket")&&error.isEmpty()){m_failureMessage.clear();m_failurePath.clear();}
    if(!m_failureMessage.isEmpty())status=m_failureMessage;
    if(uncertain>0||!error.isEmpty()||unknown){
        status=unknown?tr("Log delivery pending — determining the number of unconfirmed results"):tr("%L1 results awaiting confirmed log storage").arg(uncertain);
        if(localFailure)status+=tr(" — local recovery storage failed; further events may be missing");
        else if(localPending)status+=tr(" — waiting for local recovery storage; durability is unconfirmed");
        else if(retained)status+=tr(" — events retained locally; retrying");
        if(!error.isEmpty())status+=" — "+error;
    }
    m_text->setToolTip(status);m_status->setToolTip(m_model->path());
    if(!m_exporting)showStatus(unknown||uncertain>0||!error.isEmpty()||!m_failureMessage.isEmpty()||!m_model->hasCounts()||m_model->hasWarning()||m_model->operationOnly()?status:QString());
}
void FileLogPanel::showStatus(const QString &status){m_status->setText(status);m_status->setVisible(!status.isEmpty());}
void FileLogPanel::failure(const QString&path,const QString&message){if(!path.isEmpty()&&path==m_requestedPath){m_failurePath=path;m_failureMessage=message;refresh();}}
void FileLogPanel::exportLog(){const auto output=QFileDialog::getSaveFileName(this,tr("Save file log"),QDir::homePath()+"/WinixCopy.log",tr("Text logs (*.log *.txt)"));if(!output.isEmpty())exportTo(output);}
void FileLogPanel::exportTo(const QString &output){
    if(m_exporting||output.isEmpty()||m_model->path().isEmpty())return;
    const QString input=m_model->path(),token=m_token;
    const auto out=QFileInfo(output),in=QFileInfo(input);
    // Compare resolved parent directories too: an alias of the log folder
    // must not allow replacing a live lease or a not-yet-created WAL file.
    const auto resolved=[](const QFileInfo &file){
        const auto parent=QFileInfo(file.absolutePath()).canonicalFilePath();
        return (parent.isEmpty()?file.absolutePath():parent)+"/"+file.fileName();
    };
    const auto destination=resolved(out),source=resolved(in);
    for(const auto &suffix:QStringList{"","-wal","-shm","-journal",".lease",".access"}){
        const QFileInfo companion(input+suffix);
        if(destination==source+suffix||(!out.canonicalFilePath().isEmpty()&&out.canonicalFilePath()==companion.canonicalFilePath())){
            showStatus(tr("Choose a different export path."));return;
        }
    }
    m_exporting=true;showStatus(tr("Saving committed records…"));
    const auto result=std::make_shared<QString>();
    auto *thread=QThread::create([input,output,result]{
        QString error;
        {
            auto db=LogReadDatabase();db.setDatabaseName(input);db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000");QSaveFile file(output);
            if(!db.open())error=db.lastError().text();else if(!file.open(QIODevice::WriteOnly))error=file.errorString();else{
                if(!db.transaction())error=db.lastError().text();
                LogReadQuery total(db);int digits=1;bool results=false;
                if(total.exec("SELECT version,count FROM meta WHERE id=1")&&total.next()){results=total.value(0).toInt()>=7;digits=QString::number(qMax<qint64>(1,total.value(1).toLongLong())).size();}total.finish();
                if(results){if(total.exec("SELECT result_count FROM meta WHERE id=1")&&total.next())digits=qMax(4,int(QString::number(qMax<qint64>(1,total.value(0).toLongLong())).size()));else error=total.lastError().text();total.finish();}
                LogReadQuery q(db);q.setForwardOnly(true);if(!q.exec(results?QString("SELECT %1 FROM results ORDER BY seq DESC").arg(resultFields):QString("SELECT %1 FROM items ORDER BY priority DESC,activity DESC,id DESC").arg(fields)))error=q.lastError().text();
                while(error.isEmpty()&&q.next()){
                    QVariantList row;for(int i=0;i<13;++i)row.append(q.value(i));const auto line=(recordText(row,digits)+'\n').toUtf8();if(file.write(line)!=line.size())error=file.errorString();
                }
                if(error.isEmpty()&&q.lastError().isValid())error=q.lastError().text();
                q.finish();if(error.isEmpty()){if(!db.commit())error=db.lastError().text();}else db.rollback();
                if(error.isEmpty()&&!file.commit())error=file.errorString();
            }db.close();
        }
        *result=error;
    });
    // Qt drops this connection when the panel is destroyed. The worker never
    // dereferences a GUI object across threads or races its destruction.
    connect(thread,&QThread::finished,this,[this,result,output,token]{
        m_exporting=false;
        if(m_token==token)showStatus(result->isEmpty()?tr("Saved to %1").arg(output):tr("Save failed: %1").arg(*result));
    },Qt::QueuedConnection);
    connect(thread,&QThread::finished,thread,&QObject::deleteLater);thread->start();
}
