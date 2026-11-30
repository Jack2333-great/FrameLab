 #pragma once

#include <QMainWindow>
#include "core/BenchmarkSession.h"
#include "core/RealtimeFrameBuffer.h"
#include "core/BenchmarkAnalyzer.h"
#include <QTimer>
#include "core/BenchmarkRecorder.h"
#include "overlay/BenchmarkHardwareRecorder.h"
#include "core/BenchmarkFinalizer.h"
#include "core/BenchmarkRunController.h"
#ifdef FRAME_LAB_DEVELOPMENT_SIMULATION
#include "collector/SimulatedFrameSource.h"
#endif
#include "collector/PresentMonFrameSource.h"
#include <QCloseEvent>
#include <QElapsedTimer>
#include "core/BenchmarkHistoryStore.h"
#include "core/MySqlHistoryWorker.h"
#include <optional>


QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE
class BenchmarkEnvironmentWidget;
class QDialog;
class QLabel;
class QPushButton;
class WindowTitleBar;
class ApplicationShell;
class QuickHomePage;
class OverlayController;
class OverlaySettingsPage;
class BenchmarkResultView;
struct BenchmarkEvaluation;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    // 测试可注入临时历史目录和独立验证表，正式启动使用默认值。
    MainWindow(QWidget *parent = nullptr, const QString& historyDirectory = QString(), bool validationDatabase = false,
               bool quickWorkspaceMode = false);
    ~MainWindow();

    // 顶层 Quick 外壳复用现有业务控制器，不复制数据库、采集和 Session 状态。
    ApplicationShell* workspaceNavigation() const { return applicationShell; }
    QuickHomePage* workspaceHome() const { return homePage; }
    // 面向玩家的新接口直接读写业务值，不从隐藏 QLabel 推断状态。
    QString playerState() const;
    QString playerTarget() const;
    bool playerBusy() const { return benchmarkRecorder.isRecording() || pendingPlayerRecord
        || pendingConfigurationStart || pendingEnvironmentRecording || finalizingBenchmark; }
    bool playerHasResult() const { return hasCompletedBenchmarkSession; }
    bool playerRecording() const {return benchmarkRecorder.isRecording();}
    bool playerRecordingStalled() const;
    bool playerFinalizing() const {return finalizingBenchmark || closePending;}
    qint64 playerRecordingMilliseconds() const {return benchmarkRecorder.isRecording() && recordingWallClock.isValid()?recordingWallClock.elapsed():0;}
    BenchmarkSession playerResult() const { return completedBenchmarkSession; }
    QVariantList benchmarkHardwarePlots() const { return recordingHardwarePlots; }
    QVariantMap benchmarkDisplayTrend(const QVariantMap& original) const;
    QVariantMap playerResultContext() const {return completedRunContext;}
    void setPlayerDraft(const QString& group,const QString& notes){draftRunGroup=group.left(80);draftRunNotes=notes.left(4000);}
    MySqlHistoryWorker* playerHistory() { return &mysqlHistory; }
    QString playerHistoryDirectory() const { return historyStore.directory(); }
    void selectPlayerGame(const QString& process, const QString& title, const BenchmarkSession* previous = nullptr);
    void startPlayerTest();
    void stopPlayerTest();
    // 常驻监测与性能记录共享采集器；这个入口只协调资源，不写入报告。
    void refreshMonitoring();
signals:
    // 后台保存和 ETW 清理完成后，Quick 外壳才能真正关闭。
    void workspaceCloseReady();
    void playerStateChanged();
    void playerResultChanged();

protected:
    // 等待真实采集完成停止后再关闭窗口，给 ETW 会话留下清理机会。
    void closeEvent(QCloseEvent* event) override;
    // 尺寸变化时在 Qt 本轮 backing store 提交前标记完整客户区。
    void resizeEvent(QResizeEvent* event) override;
    // Qt Quick 部件可能在显示或窗口状态切换时重建顶层 HWND，需要重设 DWM 小圆角。
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;
    // Windows 原生命中测试恢复无边框窗口的边缘缩放和标题拖动。
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;

private:
    void applyNativeCornerPreference();
    // 原生拖边期间在本轮尺寸事件内提交画面，避免新窗口尺寸先露出空白区域。
    bool interactiveWindowResize = false;
    bool committingResizeFrame = false;
    bool quickWorkspace = false;
    Ui::MainWindow *ui;
    WindowTitleBar* windowTitleBar = nullptr;
    BenchmarkEnvironmentWidget* environmentEditor = nullptr;
    QDialog* environmentDialog = nullptr;
    QLabel* environmentSummary = nullptr;
    // 记录开始时复制元数据，避免停止时读取后来修改过的输入。
    BenchmarkSession recordingEnvironment;
    std::optional<double> recordingDisplayOriginMs;
    BenchmarkHardwareRecorder hardwareRecorder;
    QVariantList recordingHardwarePlots;
    void setupEnvironmentEditor();
    void updateEnvironmentSummary();
    // 该对象保留旧 JSON 目录与稳定指纹算法；正式本地历史由后台 SQLite 保存。
    BenchmarkHistoryStore historyStore;
    QPushButton* historyCompareButton = nullptr;
    void updateHistoryComparison(bool saveCurrent = false);
    void showHistoryComparison();
    MySqlHistoryWorker mysqlHistory;
    BenchmarkSessionList remoteHistory;
    QStringList remoteHistoryWarnings;
    quint64 historyRevision = 0;
    MySqlConnectionSettings mysqlSettings;
    QPushButton* databaseButton = nullptr;
    ApplicationShell* applicationShell = nullptr;
    QuickHomePage* homePage = nullptr;
    OverlayController* overlayController = nullptr;
    OverlaySettingsPage* overlaySettingsPage = nullptr;
    BenchmarkResultView* resultView = nullptr;
    quint64 homeHistoryRequest = 0;
    // 保留原仪表盘并把它放入多页面外壳，避免业务控件和对象名被重建。
    void setupApplicationPages();
    void refreshHomeHistory();
    void setupDatabaseControls(bool autoConnect);
    void showDatabaseSettings();
    void connectDatabase();
    void syncLocalHistory();
    // 使用已返回的缓存更新 UI，不在按钮回调内等待数据库。
    void refreshHistoryComparison();
    // 合并 MySQL 与本地备份，按内容指纹去重，数据库离线时仍能对比。
    std::vector<BenchmarkSession> previousHistory(QStringList* warnings = nullptr) const;
    PresentMonFrameSource presentMonSource;
    bool captureBusy = false;
    bool captureStopping = false;
    bool closePending = false;
    bool captureFailed = false;
    bool pendingPlayerRecord = false;
    bool pendingConfigurationStart = false;
    bool pendingEnvironmentRecording = false;
    bool playerOwnsCapture = false;
    QTimer playerFirstFrameDeadline;
    QTimer monitoringTimer;
    QLabel* monitoringStatus = nullptr;
    QString activeCaptureProcess;
    quint32 activeCapturePid = 0;
    quint32 failedMonitoringPid = 0;
    bool monitorOwnsCapture = false;
    bool updatingMonitoring = false;
    QElapsedTimer metricsRefreshClock;
    QElapsedTimer recordingWallClock;
    QTimer recordingEventTimer;
    QVariantMap recordingRunContext,completedRunContext;
    QString draftRunGroup,draftRunNotes;
    quintptr recordingWindow=0;
    quint32 recordingPid=0;
    int recordingForeground=-1,recordingMinimized=-1,recordingPower=-1;
    void pollRecordingEvents();
    void appendRecordingEvent(const QString& kind,const QString& label);
    qint64 previousRecordedFrameMs=0;
    double maximumRecordedGapMs=0;
    // 两种来源统一进入该函数，避免记录与曲线各用一份数据。
    void acceptFrame(const FrameData& frame);
    void setupCaptureControls();
    bool isPresentMonMode() const;
    void updateCaptureControls();
    void resetRealtimeData();
    void beginCapture(const QString& targetName = QString(), quint32 targetPid = 0);
    void endCapture();

    /*
     * 旧的测试函数。
     *
     * 之后我们会慢慢不用它，
     * 但现在先保留，方便对比测试。
     */
    void runAnalyzerTest();

    /*
     * 启动实时模拟。
     *
     * 它会创建一个 QTimer，
     * 让程序每隔一段时间自动生成一帧数据。
     */
#ifdef FRAME_LAB_DEVELOPMENT_SIMULATION
    void startRealtimeSimulation();

    /*
     * 每次 QTimer 触发时调用。
     *
     * 作用：
     * 1. 生成一帧假的 FrameData
     * 2. 加入 realtimeFrameBuffer
     * 3. 用 BenchmarkAnalyzer 分析当前缓冲区
     * 4. 输出实时结果
     */
    void generateSimulatedFrame();
#endif

    /*
     * 导出已经完成的完整 Benchmark 记录。
     *
     * 它会：
     * 1. 检查是否存在有效的 completedBenchmarkSession
     * 2. 让用户选择 CSV 保存位置
     * 3. 调用 BenchmarkCsvExporter 写入文件
     */
    void exportCurrentSessionToCsv();

    /*
     * 将已经完成的 BenchmarkSession
     * 导出为 JSON 文件。
     *
     * JSON 和 CSV 使用同一个
     * completedBenchmarkSession。
     */
    void exportCurrentSessionToJson();

    /*
     * 从 JSON 文件加载一个已经保存的
     * BenchmarkSession。
     *
     * 加载成功后，会把数据保存到
     * completedBenchmarkSession。
     */
    void loadSessionFromJson();
    void showHistoryBrowser();
    // 两种入口共用完整快照恢复逻辑，不改变仍在运行的实时数据源。
    void applyLoadedSession(const BenchmarkSession& loadSession);
    // 已完成与已加载测试共用结果排版，始终读取同一份 Session 快照。
    void showBenchmarkResult(const BenchmarkEvaluation& evaluation, const QString& finishReason = QString());

    /*
     * 模拟帧数据源。
     *
     * 它负责生成连续的 FrameData，
     * 并在内部维护模拟帧序号。
     */
#ifdef FRAME_LAB_DEVELOPMENT_SIMULATION
    SimulatedFrameSource simulatedFrameSource;
#endif

    /*
     * 实时帧缓冲区。
     *
     * 这里设置为 5000ms，
     * 表示保存最近大约 5 秒的帧数据。
     */
    RealtimeFrameBuffer realtimeFrameBuffer{5000.0};

    /*
     * 完整 Benchmark 记录器。
     *
     * 它保存从“开始测试”到“停止测试”
     * 之间产生的全部帧。
     */
    BenchmarkRecorder benchmarkRecorder;
    BenchmarkFinalizer benchmarkFinalizer;
    bool finalizingBenchmark = false;

    /*
     * 标准测试实时流程控制器。
     *
     * 它只跟踪有效数据时长和有效帧数，
     * 达到协议门槛后通知 MainWindow 自动结束记录。
     */
    BenchmarkRunController benchmarkRunController;

    /*
     * 定时器。
     *
     * 用它来模拟“实时帧数据不断进来”。
     */
    QTimer realtimeTimer;

    /*
     * 最近一次已经完成的 Benchmark 会话。
     *
     * 停止测试时构建一次，
     * 结果显示以及 CSV、JSON 导出都使用这一份数据。
     */
    BenchmarkSession completedBenchmarkSession;

    /*
     * 表示 completedBenchmarkSession
     * 当前是否保存着有效的测试结果。
     */
    bool hasCompletedBenchmarkSession = false;

    /*
     * 开始一次新的 Benchmark 测试。
     *
     * 开始后，BenchmarkRecorder 会清除上一次数据，
     * 并记录后续生成的所有帧。
     */
    void startBenchmarkRecording();

    /*
     * 停止当前 Benchmark 测试。
     *
     * 停止后不再接收新帧，
     * 已经记录的数据仍然保留，可以用于导出。
     */
    void stopBenchmarkRecording();

    // 自动结束、手动结束和采集中断共用同一条 Session 收尾路径。
    void finishBenchmarkRecording(bool automatically, bool captureInterrupted = false);

    // 把核心控制器的状态转换成进度条、倒计时和状态栏文字。
    void updateBenchmarkProgress(const BenchmarkRunProgress& progress);
    void checkRecordingFrameStall();
};
