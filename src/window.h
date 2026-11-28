// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QJsonObject>
#include <QMap>
#include <QVector>
#include <QWidget>
#include <QElapsedTimer>
#include <QTimer>
#include <QPointer>
#include "transfermetrics.h"
#include "jobduration.h"
#include "speedhistory.h"
#include <functional>

class QLabel;
class QCheckBox;
class QCloseEvent;
class QVBoxLayout;
class CaptionBar;
class GlyphButton;
class DetailsButton;
class FileLogPanel;
class FileLogModel;
class QScrollArea;
class QPushButton;

void configureWinixCopyFont();

class ProgressRing : public QWidget {
public:
    explicit ProgressRing(QWidget *parent = nullptr);
    void setProgress(double fraction, int percentage, const QJsonObject &data, const QString &status);
    double displayedFraction() const { return m_fraction; }
    int displayedPercent() const { return m_percentage; }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    double m_fraction = 0;
    int m_percentage = 0;
    bool m_paused = false, m_error = false, m_completed = false;
    QString m_status;
};

class SpeedGraph : public QWidget {
public:
    explicit SpeedGraph(QWidget *parent = nullptr);
    void updateData(const QJsonObject &data, double filteredSpeed = -1, bool speedAvailable = true);
    void setCompact(bool compact);
    bool hasMeasuredSpeed() const { return m_speedInitialized; }
    double displayedSpeed() const { return m_speed; }
    double displayedLabelSpeed() const { return m_speed; }
    double displayedFraction() const { return m_fraction; }
    double displayedScale() const { return m_scale; }
    QString speedText() const;
    const QVector<QPointF> &historySamples() const { return m_history.samples(); }
    std::function<void()> frameChanged;
protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
private:
    void animate();
    void rememberSample();
    void refreshSpeedLabel();
    QLabel *m_speedLabel;
    SpeedHistory m_history;
    QJsonObject m_data;
    bool m_compact = false;
    QTimer m_animation;
    QElapsedTimer m_clock;
    double m_frameAt = 0;
    double m_fraction = 0, m_targetFraction = 0, m_progressVelocity = 0;
    double m_speed = 0, m_targetSpeed = 0, m_velocity = 0;
    double m_scale = 0;
    bool m_initialized = false, m_speedInitialized = false;
};

class JobCard : public QWidget {
public:
    explicit JobCard(std::function<void(QString)> command, QWidget *parent = nullptr);
    ~JobCard() override;
    void updateData(const QJsonObject &data);
    void suspendReporting();
    bool reportingSuspended() const { return m_reportingSuspended; }
    bool logsVisible() const;
    QJsonObject logPresentation() const;
    void loggingFailure(const QString &path,const QString &message);
    void setLogHeight(int height);
    void setSeparator(bool visible);
    int measureHeightForWidth(int width);
    void fitToWidth(int width,int extraLogHeight=0);
    int displayedPercent() const;
    QJsonObject presentation() const;
    FileLogModel *logModel() const {return m_logModel;}
    QJsonObject data;
    std::function<void()> geometryChanged;
    std::function<void()> progressChanged;
    std::function<void()> logVisibilityChanged;
    std::function<void(int)> logResizeRequested;
protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
private:
    void refreshMetrics();
    void refreshProgress();
    void refreshItemProgress();
    void refreshLog();
    void ensureLogPanel();
    QLabel *m_description, *m_percentage, *m_itemCaption, *m_file, *m_time, *m_duration, *m_size, *m_progress,
        *m_source, *m_destination, *m_error = nullptr;
    GlyphButton *m_pause, *m_cancel;
    DetailsButton *m_details;
    QWidget *m_detailBox, *m_graphPanel;
    ProgressRing *m_ring;
    SpeedGraph *m_graph;
    TransferMetrics m_metrics;
    JobDuration m_durationClock;
    QElapsedTimer m_clock;
    QTimer m_metricsTimer;
    FileLogModel *m_logModel;
    QTimer m_logTimer;
    QPushButton *m_logButton=nullptr;
    QWidget *m_upper=nullptr;
    FileLogPanel *m_logPanel=nullptr;
    int m_logHeight=220;
    bool m_reportingSuspended=false;
};

class ProgressWindow : public QWidget {
public:
    explicit ProgressWindow(std::function<void(QString,QString)> control, std::function<void(bool)> enable);
    ~ProgressWindow() override;
    void updateJob(const QString &token, const QJsonObject &data);
    void removeJob(const QString &token);
    void expireJob(const QString &token);
    bool autoCloseEnabled() const;
    bool usesWinixStyleTitleBar() const { return m_customTitleBar; }
    void refreshWindowPreferences();
    void clearJobs();
    void suspendPresentation();
    void setIntegrationState(bool enabled, bool connected);
    void reveal(bool activate = true, const QString &activationToken = {});
    void loggingFailure(const QString &path,const QString &message);
    QJsonObject logPresentation() const;
    void toggleMaximize();
    QMap<QString, JobCard *> cards;
protected:
    bool event(QEvent *) override;
    bool eventFilter(QObject *,QEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
private:
    void updatePalette();
    void applyTitleBarPreference();
    bool m_customTitleBar = true;
    void fitContents();
    void refreshCaption();
    void refreshStatus();
    void saveGeometryPreferences(bool force=false);
    void resetForNewOperation();
    void resetProgressSize();
    void updateResizeControls();
    void scheduleFit();
    bool logsVisible() const;
    bool canResize() const;
    bool canMaximize() const;
    void resizeLog(const QString &token,int height);
    int automaticHeightLimit() const;
    void rememberAnchor();
    void restoreAnchor();
    void watchScreen();
    QRect boundedNormal(const QRect &geometry) const;
    QVBoxLayout *m_jobs;
    QWidget *m_progressPanel=nullptr;
    QWidget *m_empty;
    QLabel *m_status;
    QCheckBox *m_enabled;
    CaptionBar *m_caption=nullptr;
    QScrollArea *m_scroll=nullptr;
    QPointer<JobCard> m_anchor;
    int m_anchorOffset=0,m_scrollGutter=0,m_preferredFrameHeight=162;
    bool m_fitPending=false,m_fitDirty=true,m_layoutReady=false;
    QMetaObject::Connection m_screenConnection;
    QWidget *m_sizeGrip = nullptr;
    std::function<void(QString,QString)> m_control;
    std::function<void(bool)> m_enable;
    bool m_placed = false;
    bool m_fitting = false, m_manualSize = false, m_positionChanged = false;
    bool m_manualHeight = false;
    QRect m_normalRect,m_resizeRect;
    QPoint m_resizeStart;
    Qt::Edges m_resizeEdges;
    QString m_logToken;
    QString m_integrationStatus;
    bool m_closeRequested=false;
    bool m_maximizePending=false,m_wasMaximized=false;
    quint64 m_geometryGeneration=0;
};
