#pragma once
#include "MySqlConnectionSettings.h"
#include "BenchmarkSession.h"
#include "BenchmarkHistoryPage.h"
#include "WorkerRequestMailbox.h"
#include <QVariantMap>
#include <QObject>
#include <QThread>
#include <QThreadPool>
#include <QStringList>
#include <atomic>
#include <memory>

using BenchmarkSessionList = std::vector<BenchmarkSession>;

/* 数据库后台服务的主线程入口。
 * MainWindow 只投递 Session 副本并接收结果，不接触后台的 SQL 连接。
 * 真正的仓库在 QThread 内创建、使用和销毁；线程串行执行保存任务。
 */
class MySqlHistoryWorker : public QObject
{
    Q_OBJECT
public:
    explicit MySqlHistoryWorker(bool validationTable = false, QObject* parent = nullptr,
                                const QString& sqlitePath = QString(),
                                const QString& legacyJsonDirectory = QString());
    ~MySqlHistoryWorker();
    // 以下入口只在 GUI/调用者线程使用；返回立即，不等待数据库。
    quint64 connectDatabase(const MySqlConnectionSettings& settings, bool persist = false);
    void save(const BenchmarkSession& session,const QVariantMap& context={});
    void annotate(const QString& id,const QString& group,const QString& notes);
    void previous(const BenchmarkSession& current, quint64 revision);
    // 旧浏览入口提供有预算的完整快照；正式历史使用 page()/report() 按需读取。
    quint64 browse(const QString& directory);
    quint64 browseTrash();
    void setTrashed(const QString& id, bool trashed);
    quint64 page(const BenchmarkHistoryQuery& query);
    // 摘要不能导出：选中后才读取完整数据，在 CPU 池严格校验。
    quint64 loadRecord(const QString& id, bool requireEligible=false);
    bool usesLocalStorage() const { return localConfigured; }
    quint64 report(const QStringList& ids,double from=0,double to=0,
                   std::shared_ptr<const BenchmarkSession> completed={},const QVariantMap& context={});
    void chooseLatest(const QString& process,const QString& game,quint64 revision);
    quint64 overview();
    void synchronize(const QString& directory);
    void useLocalOnly();
    // 拒绝新任务，取消剩余批量同步，排空此前已投递的保存后退出。
    void shutdown();
    bool isConnected() const { return connected; }
    bool isLocalReady() const { return localReady; }
    bool isStopped() const { return stoppedFlag; }
    bool isStopping() const { return stopping.load(); }
    const MySqlConnectionSettings& settings() const { return activeSettings; }
signals:
    void connectionFinished(quint64 request, bool success, bool retainedConnection, const QString& error);
    void localStorageReady(bool success, int imported, int skipped, const QString& error);
    void saveFinished(bool success, const QString& error);
    void historyReady(quint64 revision, const BenchmarkSessionList& history, const QStringList& warnings);
    void browseReady(quint64 request, const BenchmarkSessionList& history, const QStringList& warnings);
    void trashChanged(bool success, const QString& error);
    void pageReady(quint64 request,const BenchmarkHistoryPage& page);
    void recordReady(quint64 request,const BenchmarkSession& session,const QString& error);
    void reportReady(quint64 request,const QVariantMap& report,const QString& error);
    void contextSaved(const QString& id,bool success,const QString& error);
    void configurationReady(quint64 revision,const QString& process,const QString& game,const BenchmarkHistorySummary& previous);
    void queryFailed(const QString& error);
    void overviewReady(quint64 request,const BenchmarkSessionList& summaries,int eligible,int testCount,int gameCount);
    void syncProgress(int processed, int total);
    void syncFinished(int imported, int skipped, bool cancelled);
    void stopped();
private:
    struct State;
    std::unique_ptr<State> state;
    QThread databaseThread;
    QThreadPool reportPool;
    bool databaseFinished = false;
    QObject* context;
    std::atomic_bool stopping{false};
    bool stoppedFlag = false;
    bool connected = false;
    bool localReady = false;
    bool initializingLocal = false;
    std::atomic<quint64> requestCounter{0};
    WorkerRequestMailbox connectionMailbox,previousMailbox,browseMailbox,configurationMailbox,overviewMailbox;
    std::atomic_int acceptedSaves{0};
    std::atomic<quint64> browseCounter{0},previousCounter{0},configurationCounter{0},overviewCounter{0};
    MySqlConnectionSettings activeSettings;
    // 两个有界邮箱：每类最多一个运行任务和一个被覆盖的最新请求。
    bool pageActive=false,reportActive=false,loadActive=false,localConfigured=false;
    quint64 loadCounter=0;
    QString pendingLoadId;
    bool pendingLoadEligible=false;
    void dispatchLoad();
    quint64 pageCounter=0;
    std::atomic<quint64> reportCounter{0};
    BenchmarkHistoryQuery pendingPage;
    struct ReportQuery { QStringList ids;double from=0,to=0;std::shared_ptr<const BenchmarkSession> completed;QVariantMap context; } pendingReport;
    void dispatchPage();
    void dispatchReport();
    void initializeLocalNext();
    void completeLocalInitialization(bool ok,int imported,int skipped,const QString& error);
    // 每次只同步一个文件，再归还后台事件循环，保存/关闭任务可在文件之间执行。
    void synchronizeNext(quint64 generation);
    void finishDatabaseShutdown();
};
