// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QAbstractTableModel>
#include <QMap>
#include "logreader.h"
#include <QWidget>
#include <QTimer>
#include <QAbstractScrollArea>
#include <QSet>
class QLabel;
class QHeaderView;

class FileLogModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Number, Time, Operation, Name, Size, State, Details, Source, Destination, Kind, Started, Finished, Duration, Error, Columns };
    explicit FileLogModel(QObject *parent=nullptr);
    ~FileLogModel() override;
    bool open(const QString &path);
    bool refresh();
    void clear();
    QString textLine(int row,int idWidth=0) const;
    QStringList textFields(int row) const;
    int rowCount(const QModelIndex &parent={}) const override;
    int columnCount(const QModelIndex &parent={}) const override;
    QVariant data(const QModelIndex &index,int role=Qt::DisplayRole) const override;
    QVariant headerData(int section,Qt::Orientation orientation,int role) const override;
    QString status() const {return m_status;}
    bool hasWarning() const {return m_hasWarning;}
    QString path() const {return m_path;}
    int cachedRows() const;
    bool hasCounts() const {return m_revision>=0;}
    qint64 itemCount() const {return m_total;}
    qint64 completedCount() const {return m_completed;}
    bool operationOnly() const {return m_operationOnly;}
    bool inventoryComplete() const {return m_inventoryComplete;}
    bool resultLog() const {return m_resultLog;}
    int idDigits() const;
Q_SIGNALS:
    void snapshotChanged();
private:
    friend class LogTextView;
    QByteArray m_headerState;
    QSet<int> m_manualColumns;
    void close();
    LogReadDatabase m_db;
    QString m_path,m_status;
    int m_count=0;
    qint64 m_revision=-1;
    qint64 m_total=0,m_completed=0,m_results=0;
    bool m_hasScopeColumn=false,m_operationOnly=false,m_hasCompletedColumn=false,m_inventoryComplete=false,m_hasWarning=false,m_resultLog=false,m_hasFailedColumn=false;
    mutable QMap<int,QVector<QVariantList>> m_pages;
};

// Paint only the visible lines. A million records never becomes a million
// QTextDocument blocks or widget layout items.
class LogTextView : public QAbstractScrollArea {
public:
    explicit LogTextView(FileLogModel *model,QWidget *parent=nullptr);
    void setModel(FileLogModel *model);
    void resetView();
    void copySelection();
protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void changeEvent(QEvent *) override;
    bool eventFilter(QObject *,QEvent *) override;
    bool viewportEvent(QEvent *) override;
private:
    QVector<int> columnWidths() const;
    qint64 rowOffset(int row) const;
    int rowAtOffset(qint64 offset) const;
    qint64 scrollOffset() const;
    void updateRange();
    void updateHeader();
    void updateColors();
    void applyColumnWidths();
    void restoreHeader();
    void rememberHeader();
    int minimumColumnWidth(int column) const;
    int rowAt(int y) const;
    FileLogModel *m_model;
    QHeaderView *m_header=nullptr;
    bool m_applyingHeader=false;
    QPalette m_applicationPalette;
    bool m_applicationDark=false;
    int m_anchor=-1,m_selected=-1,m_lineHeight=20;
    double m_scrollScale=1;
    QString m_headerPath;
    int m_previousRows=0;
    qint64 m_previousOffset=0;
    bool m_preserveResults=false;
};

class FileLogPanel : public QWidget {
public:
    explicit FileLogPanel(QWidget *parent=nullptr);
    void setOperation(const QString &token,const QString &path={},const QString &error={},FileLogModel *model=nullptr);
    QString token() const {return m_token;}
    void failure(const QString &path,const QString &message);
    FileLogModel *model() const {return m_model;}
    void exportTo(const QString &path);
protected:
    bool eventFilter(QObject *,QEvent *) override;
private:
    void refresh();
    void updateStatus();
    void showStatus(const QString &status);
    void exportLog();
    FileLogModel *m_model;
    FileLogModel *m_ownedModel;
    LogTextView *m_text;
    QLabel *m_status;
    QTimer m_timer;
    QString m_token,m_requestedPath;
    QString m_failurePath,m_failureMessage;
    bool m_exporting=false;
};
