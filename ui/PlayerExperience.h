#pragma once
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QThread>
#include <memory>
#include "core/BenchmarkSession.h"
class MainWindow;

// 玩家流程的直接值接口。新页面不通过隐藏 QLabel/QComboBox 读取业务状态。
class PlayerExperience : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList windows READ windows NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY workflowChanged)
    Q_PROPERTY(QString target READ target NOTIFY workflowChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY workflowChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY changed)
    Q_PROPERTY(bool trashMode READ trashMode NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(int page READ page NOTIFY changed)
    Q_PROPERTY(bool historyLoading READ historyLoading NOTIFY changed)
    Q_PROPERTY(bool reportLoading READ reportLoading NOTIFY changed)
    Q_PROPERTY(QStringList groups READ groups NOTIFY changed)
    Q_PROPERTY(QString draftGroup READ draftGroup WRITE setDraftGroup NOTIFY contextChanged)
    Q_PROPERTY(QString draftNotes READ draftNotes WRITE setDraftNotes NOTIFY contextChanged)
    Q_PROPERTY(bool contextSaving READ contextSaving NOTIFY changed)
    Q_PROPERTY(QVariantMap primaryReport READ primaryReport NOTIFY changed)
    Q_PROPERTY(QVariantMap overlayKinds READ overlayKinds NOTIFY changed)
    Q_PROPERTY(QVariantList references READ references NOTIFY changed)
    Q_PROPERTY(bool anyOverlay READ anyOverlay NOTIFY changed)
    Q_PROPERTY(bool browsingReferences READ browsingReferences NOTIFY changed)
    Q_PROPERTY(QString currentReportId READ currentReportId NOTIFY changed)
public:
    explicit PlayerExperience(MainWindow* controller, QObject* parent=nullptr);
    ~PlayerExperience() override;
    QVariantList windows() const { return windowRows; }
    QVariantList history() const { return historyRows; }
    QVariantMap report() const;
    QVariantMap primaryReport() const;
    QVariantMap overlayKinds()const{return overlayFlags;}
    QVariantList references()const;
    bool anyOverlay()const;
    bool browsingReferences()const{return referenceBrowsing;}
    QString currentReportId()const;
    Q_INVOKABLE void enterHistory();
    Q_INVOKABLE void openHistory(const QString& game=QString());
    Q_INVOKABLE void browseReports();
    Q_INVOKABLE void browseReferences();
    Q_INVOKABLE void setReferenceChecked(const QString& id,bool checked);
    Q_INVOKABLE QStringList curveReferences(const QString& key)const;
    Q_INVOKABLE bool reportFullyOverlaid(const QString& id)const;
    Q_INVOKABLE bool setCurveReferences(const QString& key,const QStringList& ids);
    Q_INVOKABLE void clearCurveOverlay(const QString& key){setCurveReferences(key,{});}
    QString state() const;
    QString target() const;
    bool busy() const;
    bool scanning() const { return scanThread!=nullptr; }
    bool trashMode() const { return showingTrash; }
    int total() const { return totalRows; }
    int page() const { return currentPage; }
    bool historyLoading() const { return loadingHistory; }
    bool reportLoading() const { return loadingReport; }
    QStringList groups()const{return groupNames;}
    QString draftGroup()const{return runGroup;}
    QString draftNotes()const{return runNotes;}
    bool contextSaving()const{return savingContext;}
    void setDraftGroup(const QString& value);
    void setDraftNotes(const QString& value);
    Q_INVOKABLE void saveContext(const QString& group,const QString& notes);
    Q_INVOKABLE void scan();
    Q_INVOKABLE void choose(const QString& process, const QString& game);
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void refresh(bool trash=false);
    Q_INVOKABLE void turnPage(int page);
    Q_INVOKABLE void filter(const QString& game, const QString& configuration, int days=0,const QString& group={});
    Q_INVOKABLE void showReport(const QString& id);
    Q_INVOKABLE void showCurrentReport();
    Q_INVOKABLE void zoom(double fromSeconds, double toSeconds);
    Q_INVOKABLE void selectRange(double fromSeconds,double toSeconds);
    Q_INVOKABLE void cancelSelection(){zoom(0,0);}
    Q_INVOKABLE void exportSelectionImage(bool showDisplayedFps=true);
    Q_INVOKABLE void compare(const QStringList& ids);
    Q_INVOKABLE void remove(const QString& id);
    Q_INVOKABLE void restore(const QString& id);
    Q_INVOKABLE void exportImage(bool showDisplayedFps=true);
    bool saveReportImage(const QString& path,bool selection=false,bool showDisplayedFps=true) const;
    Q_INVOKABLE void preset(int index);
signals:
    void changed();
    void workflowChanged();
    void reportRequested();
    void message(const QString& text);
    void contextChanged();
    void contextUpdateFinished(bool success);
private:
    QVariantMap displayReport(const QVariantMap& raw)const;
    void requestComparison();
    bool applyOverlayChoices(const QVariantMap& next);
    void requestPage();
    void beginReport(const QStringList& ids,double from=0,double to=0,
                     std::shared_ptr<const BenchmarkSession> completed={});
    MainWindow* controller;
    QThread* scanThread=nullptr;
    quint64 historyRequest=0;
    quint64 reportRequest=0,choiceRevision=0;
    bool loadingHistory=false,loadingReport=false,choosing=false,startAfterChoice=false;
    bool showingTrash=false;
    QString gameFilter, configFilter,groupFilter,runGroup,runNotes;
    QStringList groupNames;
    bool savingContext=false;
    QString contextSaveId;
    int daysFilter=0;
    int totalRows=0,currentPage=0;
    QStringList reportIds;
    QVariantMap fullReportValues;
    QVariantList windowRows, historyRows;
    QVariantMap reportValues;
    QVariantMap overlayFlags;
    QMap<QString,QVariantMap> referenceCatalog;
    QVariantMap previousOverlayFlags;
    QString referenceBaseId,pendingPrimaryId;
    QString pendingRemovedPrimary;
    bool referenceBrowsing=false,openLatestPending=false;
};
