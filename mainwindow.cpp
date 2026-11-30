#include "mainwindow.h"
#include "core/GameRulesUpdater.h"
#include "core/GameConfigurationRules.h"
#include "core/BenchmarkEnvironmentSnapshot.h"
#include "core/BenchmarkReport.h"
#include "core/BenchmarkRunContext.h"
#include "overlay/GameWindowLocator.h"
#include <QSet>
#include "ui_mainwindow.h"
#include <QDebug>
#include "core/BenchmarkSession.h"
#include "core/GameProfile.h"
#include "core/GameConfigurationDetector.h"
#include "core/MockGameProfileProvider.h"
#include "core/BenchmarkSessionBuilder.h"
#include "core/BenchmarkProtocol.h"
#include "core/RealtimeFrameBuffer.h"
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPushButton>
#include "core/BenchmarkCsvExporter.h"
#include "core/BenchmarkJsonExporter.h"
#include "core/BenchmarkJsonLoader.h"
#include <QFile>
#include <QDir>
#include <QCoreApplication>
#include <QLibrary>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QShowEvent>
#include <QFileInfo>
#include <QDialog>
#include <QDialogButtonBox>
#include <QCheckBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QScrollBar>
#include <QVBoxLayout>
#include <cmath>
#include "ui/BenchmarkEnvironmentWidget.h"
#include "ui/BenchmarkResultView.h"
#include "ui/BenchmarkComparisonDialog.h"
#include "ui/BenchmarkHistoryDialog.h"
#include "ui/ApplicationShell.h"
#include "ui/QuickHomePage.h"
#include "overlay/OverlayController.h"
#include "ui/OverlaySettingsPage.h"
#include "ui/WindowTitleBar.h"
#include "ui/AppIcon.h"
#include "ui/CardShadow.h"
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#endif

#ifdef Q_OS_WIN
namespace {
// 原生兜底与双层外壳的地板完全同色，不预先延伸内容层中的深色星图。
// 内容还未跟上时先显示安静的浅白背景，而不是一条黑色或旧渐变。
void paintResizeBackdrop(HDC dc, HWND hwnd)
{
    RECT client{};
    if (!dc || !GetClientRect(hwnd, &client) || client.right <= 0 || client.bottom <= 0) return;
    const int savedDc = SaveDC(dc);
    const HBRUSH brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, RGB(245, 243, 247));
    FillRect(dc, &client, brush);
    if (savedDc) RestoreDC(dc, savedDc);
}
}
#endif

namespace {
QString bundledCapturePath()
{
    // 先找发布包内的组件；工程路径仅是本地开发/独立测试的兼容回退。
    const QDir appDirectory(QCoreApplication::applicationDirPath());
    const QStringList candidates{
        appDirectory.filePath("capture/PresentMon-2.5.1-x64.exe"),
        appDirectory.absoluteFilePath("../../tools/PresentMon/PresentMon-2.5.1-x64.exe")};
    for (const auto& path : candidates) if (QFileInfo(path).isFile()) return QDir::cleanPath(path);
    return {};
}
}


MainWindow::MainWindow(QWidget *parent, const QString& historyDirectory, bool validationDatabase, bool quickWorkspaceMode)
    : QMainWindow(parent)
    , quickWorkspace(quickWorkspaceMode)
    , ui(new Ui::MainWindow)
    , historyStore(historyDirectory)
    , mysqlHistory(validationDatabase,this,QDir(historyStore.directory()).filePath("frame-lab.sqlite"),historyStore.directory())

{
    // 原生 Quick 拥有自己的表面，但不能连带把侧栏与整块地板变成原生子窗。
    // 否则右侧中段命中的是地板子 HWND，而不是负责原生拉伸的主窗口。
    QCoreApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    ui->setupUi(this);
    // 不再常驻底部状态文字；Quick 外壳把 messageChanged 转成短时通知。
    ui->statusbar->hide();
    // 自绘标题栏创建前先设置窗口图标，保证标题栏和系统窗口图标一致。
    setWindowIcon(FrameLab::appIcon());
    // Windows 保留原生窗口状态能力，只在 nativeEvent 中去掉系统标题区域。
    // Qt 的 FramelessWindowHint 会用 MoveWindow 代替原生最大化，导致动效瞬切。
#ifndef Q_OS_WIN
    setWindowFlag(Qt::FramelessWindowHint);
#endif
    windowTitleBar = new WindowTitleBar(this);
    // 使用独立 menuWidget 放在内容之上，现有 dashboardLayout 的索引保持不变。
    setMenuWidget(windowTitleBar);
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    applyNativeCornerPreference();
#endif
    // 样式打包为 Qt 资源，不依赖运行时工作目录。
    QFile styleFile(":/ui/dashboard.qss");
    if (styleFile.open(QIODevice::ReadOnly)) setStyleSheet(QString::fromUtf8(styleFile.readAll()));
    ui->dashboardLayout->setContentsMargins(24, 18, 24, 12);
    ui->dashboardLayout->setSpacing(12);
    ui->brand->setMaximumHeight(68);
    ui->captureStateLabel->setFixedHeight(34);
    ui->captureStateLabel->setMaximumWidth(240);
    ui->capturePanel->setMaximumHeight(180);
    ui->realtimeMetricsWidget->setMaximumHeight(122);
    // 测试页现有 Designer 结构保持不变；阴影只绘边缘，不离屏合成整个面板。
    for (QFrame* panel : {ui->capturePanel, ui->benchmarkResultWidget,
                          ui->fpsCard, ui->timeCard, ui->lowCard}) {
        installCardShadow(panel);
    }
    ui->captureHintLabel->setWordWrap(true);
    ui->benchmarkResultLabel->setTextFormat(Qt::PlainText);
    resultView = new BenchmarkResultView(ui->resultContent);
    ui->resultContentLayout->addWidget(resultView);
    resultView->hide();
    ui->captureHintLabel->setTextFormat(Qt::PlainText);
    ui->benchmarkProgressLabel->setTextFormat(Qt::PlainText);
    ui->benchmarkProgressBar->setValue(0);
    setupEnvironmentEditor();
    setupDatabaseControls(historyDirectory.isEmpty());

    /*
     * 程序刚启动时还没有开始 Benchmark。
     *
     * 因此：
     * 1. 可以点击开始
     * 2. 不可以点击停止
     * 3. 还没有数据可以导出
     */
    ui->startBenchmarkButton->setEnabled(true);
    ui->stopBenchmarkButton->setEnabled(false);
    ui->exportCsvButton->setEnabled(false);
    ui->exportJsonButton->setEnabled(false);
#ifndef FRAME_LAB_DEVELOPMENT_SIMULATION
    // 本地历史自动管理；格式导入/调试连接留在开发端，玩家无需配置。
    ui->exportJsonButton->hide();
    ui->loadJsonButton->hide();
    ui->exportCsvButton->setText("导出报告");
#endif

    /*
   * 程序刚启动时还没有完整的 Benchmark 结果。
    */
    ui->benchmarkResultLabel->setText(
        "尚未完成 Benchmark 测试。"
        );

    /*
    * 在窗口底部显示当前 Benchmark 状态。
    */
    ui->statusbar->showMessage(
        "准备就绪：点击“开始测试”开始记录。"
        );

    /*
     * 点击“导出 CSV”按钮时，
     * 调用 exportCurrentSessionToCsv()。
     */
    connect(
        ui->exportCsvButton,
        &QPushButton::clicked,
        this,
        &MainWindow::exportCurrentSessionToCsv
        );

    /*
     * 点击“导出 JSON”按钮时，
     * 调用 exportCurrentSessionToJson()。
     */
    connect(
        ui->exportJsonButton,
        &QPushButton::clicked,
        this,
        &MainWindow::exportCurrentSessionToJson
        );

    /*
     * 点击“加载 JSON”按钮时，
     * 让用户选择一个已经保存的 JSON 文件。
     */
    connect(
        ui->loadJsonButton,
        &QPushButton::clicked,
        this,
        &MainWindow::loadSessionFromJson
        );
    connect(ui->historyBrowseButton,&QPushButton::clicked,this,&MainWindow::showHistoryBrowser);

    /*
     * 点击“开始测试”按钮时，
     * 开始记录一次新的 Benchmark。
     */
    connect(
        ui->startBenchmarkButton,
        &QPushButton::clicked,
        this,
        &MainWindow::startBenchmarkRecording
        );

    /*
     * 点击“停止测试”按钮时，
     * 停止当前 Benchmark 记录。
     */
    connect(
        ui->stopBenchmarkButton,
        &QPushButton::clicked,
        this,
        &MainWindow::stopBenchmarkRecording
        );

#ifdef FRAME_LAB_DEVELOPMENT_SIMULATION
    startRealtimeSimulation();
#endif
    setupCaptureControls();
    setupApplicationPages();
    recordingEventTimer.setInterval(500);
    connect(&recordingEventTimer,&QTimer::timeout,this,[this]{
        pollRecordingEvents();
        checkRecordingFrameStall();
    });
}

void MainWindow::setupApplicationPages()
{
    // Designer 中的完整仪表盘继续作为测试页内容；外层滚动保证小窗口也能触及所有操作。
    QWidget* gameTestPage = takeCentralWidget();
    gameTestPage->setMinimumHeight(960);
    auto* gameTestScroll = new QScrollArea;
    gameTestScroll->setWidgetResizable(true);
    gameTestScroll->setFrameShape(QFrame::NoFrame);
    gameTestScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    gameTestScroll->setWidget(gameTestPage);
    homePage = new QuickHomePage(nullptr, quickWorkspace);
    const QString overlaySettingsFile = historyStore.directory().isEmpty() ? QString()
        : QDir(historyStore.directory()).filePath("overlay-settings.json");
    overlayController = new OverlayController(this, overlaySettingsFile, this);
    connect(overlayController->sensorSource(),&HardwareSensorSource::snapshotReady,this,
        [this](const HardwareSensorSnapshot& snapshot) {
            if(!benchmarkRecorder.isRecording())return;
            const double previous=hardwareRecorder.lastSampleSeconds();
            const double seconds=recordingWallClock.elapsed()/1000.0;
            hardwareRecorder.accept(snapshot,seconds);
            // 只在新硬件采样到达时生成最近120秒曲线，不随100ms界面轮询重扫完整记录。
            if(hardwareRecorder.lastSampleSeconds()!=previous)
                recordingHardwarePlots=BenchmarkReport::hardwarePlots(hardwareRecorder.data(),std::max(0.0,seconds-120),seconds,seconds,seconds*1000,recordingEnvironment.gpuName);
        });
    overlaySettingsPage = new OverlaySettingsPage(overlayController);
    applicationShell = new ApplicationShell(homePage, gameTestScroll, overlaySettingsPage,
                                            this);
    setCentralWidget(applicationShell);
    connect(windowTitleBar, &WindowTitleBar::sidebarToggleRequested, applicationShell, &ApplicationShell::toggleSidebar);
    connect(windowTitleBar, &WindowTitleBar::pageRequested, applicationShell, [this](int page) {
        applicationShell->setCurrentPage(static_cast<ApplicationShell::Page>(page));
    });
    connect(windowTitleBar, &WindowTitleBar::historyRequested, this, &MainWindow::showHistoryBrowser);
    connect(applicationShell, &ApplicationShell::currentPageChanged, overlayController,
            [this](ApplicationShell::Page page) {
        if (page == ApplicationShell::Page::Home && homePage) homePage->playEntryTransition();
        overlayController->setConfigurationVisible(page == ApplicationShell::Page::Overlay);
    });
    setMinimumSize(1080, 800);
    resize(1280, 840);

    connect(homePage, &QuickHomePage::startTestRequested, this, [this] {
        applicationShell->setCurrentPage(ApplicationShell::Page::GameTest);
    });
    connect(homePage, &QuickHomePage::refreshRequested, this, &MainWindow::refreshHomeHistory);
    connect(homePage, &QuickHomePage::browseHistoryRequested, this, &MainWindow::showHistoryBrowser);
    // 内置规则直接可用。发行方可独立配置 HTTPS 规则来源。
    const QString rulesService = qEnvironmentVariable("FRAME_LAB_GAME_RULES_SERVICE_URL");
    if (!rulesService.isEmpty()) {
        auto* updater = new GameRulesUpdater(GameConfigurationRules::defaultCatalogPath(), this);
        updater->startForService(QUrl(rulesService));
    }

    const auto environment = environmentEditor->snapshot();
    homePage->setHardware(environment.cpuName, environment.gpuName);
    connect(&mysqlHistory, &MySqlHistoryWorker::overviewReady, this,
            [this](quint64 id, const BenchmarkSessionList& sessions, int,int testCount,int gameCount) {
        if (closePending || id != homeHistoryRequest || !homePage) return;
        homePage->setHistory(sessions);
        homePage->snapshot()->setHistoryCounts(testCount,gameCount);
    });
    refreshHomeHistory();
    // 已保存过悬浮窗目标时优先恢复用户选择；首次使用才沿用采集页中的进程名。
    if (overlayController->settings().targetProcessName.isEmpty())
        overlayController->setTargetProcessName(ui->processNameEdit->text());
    connect(ui->processNameEdit, &QLineEdit::textChanged,
            overlayController, &OverlayController::setTargetProcessName);
    connect(overlayController, &OverlayController::statusChanged, this,
            [this](const QString& status, bool error) {
        if (error) ui->statusbar->showMessage(status, 5000);
    });
    overlayController->start();
    monitoringStatus = new QLabel(this);
    monitoringStatus->setObjectName("overlayMonitoringStatus");
    monitoringStatus->hide(); // Quick读取业务值，不创建游离在旧窗口左上角的文字。
    monitoringTimer.setInterval(500);
    connect(&monitoringTimer, &QTimer::timeout, this, &MainWindow::refreshMonitoring);
    connect(overlayController, &OverlayController::settingsChanged, this, [this] {
        failedMonitoringPid = 0;
        QTimer::singleShot(0, this, &MainWindow::refreshMonitoring);
    });
    monitoringTimer.start();
}

void MainWindow::refreshHomeHistory()
{
    if (!homePage || closePending || mysqlHistory.isStopped()) return;
    homeHistoryRequest = mysqlHistory.overview();
}

void MainWindow::setupEnvironmentEditor()
{
    // 独立编辑窗口复用主窗口深色样式，不挤占实时图表空间。
    environmentDialog = new QDialog(this);
    environmentDialog->setObjectName("environmentDialog");
    environmentDialog->setWindowTitle("测试环境信息");
    environmentDialog->resize(600, 600);
    environmentDialog->setStyleSheet(styleSheet());
    auto* layout = new QVBoxLayout(environmentDialog);
    environmentEditor = new BenchmarkEnvironmentWidget(environmentDialog);
    connect(environmentEditor, &BenchmarkEnvironmentWidget::configurationDetected, this, &MainWindow::updateEnvironmentSummary);
    connect(environmentEditor, &BenchmarkEnvironmentWidget::configurationStateChanged, this, [this] {
        emit playerStateChanged();
    });
    connect(environmentEditor, &BenchmarkEnvironmentWidget::configurationDetected, this, [this] {
        if(closePending)return;
        if(pendingConfigurationStart) {
            pendingConfigurationStart=false;updateCaptureControls();startPlayerTest();
        } else if (pendingEnvironmentRecording) {
            pendingEnvironmentRecording = false;
            if (isPresentMonMode() && captureBusy && !captureStopping && !captureFailed) {
                // 配置读取期间游戏可能换了画面，配置就绪后仍等一帧再开始。
                pendingPlayerRecord = true;
                playerFirstFrameDeadline.start(15000);
            }
            updateCaptureControls();
            if (!isPresentMonMode()) startBenchmarkRecording();
        }
    });
    layout->addWidget(environmentEditor);
    auto* done = new QDialogButtonBox(QDialogButtonBox::Close, environmentDialog);
    done->button(QDialogButtonBox::Close)->setText("关闭");
    connect(done, &QDialogButtonBox::rejected, environmentDialog, &QDialog::hide);
    layout->addWidget(done);
    auto* row = new QHBoxLayout;
    environmentSummary = new QLabel(this);
    environmentSummary->setObjectName("environmentSummaryLabel");
    environmentSummary->setTextFormat(Qt::PlainText);
    environmentSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* edit = new QPushButton("测试环境…", this);
    edit->setObjectName("editEnvironmentButton");
    row->addWidget(environmentSummary, 1);
    row->addWidget(edit);
    historyCompareButton = new QPushButton("历史对比", this);
    historyCompareButton->setObjectName("historyCompareButton");
    historyCompareButton->hide();
    row->addWidget(historyCompareButton);
    connect(historyCompareButton, &QPushButton::clicked, this, &MainWindow::showHistoryComparison);
    ui->dashboardLayout->insertLayout(2, row);
    connect(edit, &QPushButton::clicked, environmentDialog, &QDialog::show);
    for (auto* field : environmentEditor->findChildren<QLineEdit*>()) {
        connect(field, &QLineEdit::textChanged, this, &MainWindow::updateEnvironmentSummary);
    }
    for (auto* field : environmentEditor->findChildren<QComboBox*>()) {
        connect(field, &QComboBox::currentIndexChanged, this, &MainWindow::updateEnvironmentSummary);
    }
    updateEnvironmentSummary();
}

void MainWindow::updateEnvironmentSummary()
{
    const QString text = environmentEditor->summary();
    // 长游戏名可查看悬停全文，避免摘要撑宽主窗口。
    environmentSummary->setText("测试环境：" + text.left(65));
    environmentSummary->setToolTip(text);
    if (homePage) {
        const auto environment = environmentEditor->snapshot();
        homePage->setHardware(environment.cpuName, environment.gpuName);
    }
}

void MainWindow::updateHistoryComparison(bool saveCurrent)
{
    if (saveCurrent && hasCompletedBenchmarkSession
        && !BenchmarkHistoryStore::gameKey(completedBenchmarkSession.gameName).isEmpty()) {
        mysqlHistory.save(completedBenchmarkSession,completedRunContext);
    }
    ++historyRevision;
    remoteHistory.clear(); remoteHistoryWarnings.clear();
    refreshHistoryComparison();
    // Quick 报告已有摘要基准和后台分析，不再并行读取一套旧 Widgets 全帧历史。
    if (hasCompletedBenchmarkSession && !quickWorkspace)
        mysqlHistory.previous(completedBenchmarkSession,historyRevision);
}

void MainWindow::refreshHistoryComparison()
{
    if(quickWorkspace) {
        historyCompareButton->setText("查看报告");
        historyCompareButton->setVisible(hasCompletedBenchmarkSession);
        return;
    }
    QStringList warnings;
    const auto history = hasCompletedBenchmarkSession ? previousHistory(&warnings) : std::vector<BenchmarkSession>();
    historyCompareButton->setVisible(hasCompletedBenchmarkSession && !history.empty());
    historyCompareButton->setToolTip(QString("本地历史目录：%1\n%2").arg(historyStore.directory(), warnings.join('\n')));
    if (!warnings.empty()) {
        ui->statusbar->showMessage("历史读取提示：" + warnings.front());
        ui->statusbar->setToolTip(warnings.join('\n'));
    }
}

void MainWindow::showHistoryComparison()
{
    if (!hasCompletedBenchmarkSession || benchmarkRecorder.isRecording()) return;
    if(quickWorkspace){emit playerResultChanged();return;}
    const auto history = previousHistory();
    if (history.empty()) { updateHistoryComparison(); return; }
    BenchmarkComparisonDialog dialog(completedBenchmarkSession, history, this);
    dialog.setStyleSheet(styleSheet());
    dialog.exec();
}

std::vector<BenchmarkSession> MainWindow::previousHistory(QStringList* warnings) const
{
    if(warnings)warnings->append(remoteHistoryWarnings);
    return remoteHistory;
}

void MainWindow::setupDatabaseControls(bool autoConnect)
{
#ifndef FRAME_LAB_DEVELOPMENT_SIMULATION
    autoConnect = false; // 普通发布版只用 SQLite，不读取本机学习 MySQL 凭据。
#endif
    databaseButton = new QPushButton("数据库 · 本地 SQLite",this);
    databaseButton->setObjectName("databaseSettingsButton");
#ifndef FRAME_LAB_DEVELOPMENT_SIMULATION
    databaseButton->hide();
#endif
    // 复用环境摘要行，不改变仪表盘层级与业务控件名称。
    auto* row = qobject_cast<QHBoxLayout*>(ui->dashboardLayout->itemAt(2)->layout());
    row->addWidget(databaseButton);
    connect(databaseButton,&QPushButton::clicked,this,&MainWindow::showDatabaseSettings);
    connect(&mysqlHistory,&MySqlHistoryWorker::localStorageReady,this,[this](bool success,int imported,int skipped,const QString& error) {
        if(closePending)return;
        if(!success) {
            databaseButton->setText("数据库 · SQLite 异常"); databaseButton->setToolTip(error);
            qWarning().noquote()<<"Local history initialization failed:"<<error;
            ui->statusbar->showMessage("暂时无法打开测试历史，仍可测试并导出报告。请检查磁盘空间和文件夹权限后重启。"); return;
        }
        databaseButton->setToolTip(QString("本地 SQLite 已就绪；迁移旧 JSON %1 份，跳过 %2 份。")
            .arg(imported).arg(skipped));
        updateHistoryComparison();
        refreshHomeHistory();
    });
    connect(&mysqlHistory,&MySqlHistoryWorker::queryFailed,this,[this](const QString& error){
        if(!closePending) {
            qWarning().noquote()<<"History query failed:"<<error;
            ui->statusbar->showMessage("暂时无法读取测试历史，请稍后重试。");
        }
    });
    connect(&mysqlHistory,&MySqlHistoryWorker::connectionFinished,this,[this](quint64,bool success,bool retained,const QString& error) {
        if (closePending) return;
        if (!success) {
            databaseButton->setText(retained ? "数据库 · MySQL" : "数据库 · 本地 SQLite");
            databaseButton->setToolTip(error);
            ui->statusbar->showMessage(error + " 已保留本地 SQLite 功能。");
            return;
        }
        mysqlSettings=mysqlHistory.settings();
        databaseButton->setText("数据库 · MySQL");
        databaseButton->setToolTip(QString("%1:%2 / frame_lab；本地 SQLite 同时保留").arg(mysqlSettings.host).arg(mysqlSettings.port));
        syncLocalHistory(); updateHistoryComparison();
    });
    connect(&mysqlHistory,&MySqlHistoryWorker::saveFinished,this,[this](bool success,const QString& error) {
        if (!success && !closePending) {
            qWarning().noquote()<<"History save failed:"<<error;
            ui->statusbar->showMessage("本次测试暂未保存，请及时导出报告，并检查磁盘空间和文件夹权限。");
            databaseButton->setText("数据库 · 写入异常");
        } else if(success && !error.isEmpty() && !closePending) {
            ui->statusbar->showMessage("本地 SQLite 已保存；MySQL 副本同步失败："+error);
            databaseButton->setText("数据库 · MySQL 同步异常");
        }
        if (success && !closePending) refreshHomeHistory();
    });
    connect(&mysqlHistory,&MySqlHistoryWorker::historyReady,this,[this](quint64 revision,const BenchmarkSessionList& history,const QStringList& warnings) {
        // 换游戏/开始新记录后，旧异步结果不可覆盖当前比较。
        if (closePending || revision!=historyRevision || !hasCompletedBenchmarkSession || benchmarkRecorder.isRecording()) return;
        remoteHistory=history; remoteHistoryWarnings=warnings; refreshHistoryComparison();
    });
    connect(&mysqlHistory,&MySqlHistoryWorker::syncProgress,this,[this](int processed,int total) {
        if (!closePending && mysqlHistory.isConnected()) databaseButton->setText(QString("数据库 · 同步 %1/%2").arg(processed).arg(total));
    });
    connect(&mysqlHistory,&MySqlHistoryWorker::syncFinished,this,[this](int imported,int skipped,bool cancelled) {
        if (closePending || !mysqlHistory.isConnected()) return;
        databaseButton->setText("数据库 · MySQL");
        ui->statusbar->showMessage(QString("后台同步%1：保存 %2 份，跳过 %3 份。").arg(cancelled?"已取消":"完成").arg(imported).arg(skipped));
        updateHistoryComparison();
        refreshHomeHistory();
    });
    connect(&mysqlHistory,&MySqlHistoryWorker::stopped,this,[this] {
        if (closePending && !captureBusy) QTimer::singleShot(0,this,&QWidget::close);
    });
    if (autoConnect && MySqlConnectionSettings::loadProtected(mysqlSettings))
        QTimer::singleShot(0,this,&MainWindow::connectDatabase);
}

void MainWindow::connectDatabase()
{
    databaseButton->setText("数据库 · 正在连接");
    mysqlHistory.connectDatabase(mysqlSettings);
}

void MainWindow::syncLocalHistory()
{
    // 同步只追加/幂等更新；不会删除本地文件，不会读取其他数据库。
    mysqlHistory.synchronize(historyStore.directory());
}

void MainWindow::showDatabaseSettings()
{
    if (captureBusy || benchmarkRecorder.isRecording()) {
        ui->statusbar->showMessage("请先结束采集和记录，再修改数据库连接。"); return;
    }
    QDialog dialog(this); dialog.setObjectName("databaseSettingsDialog");
    dialog.setWindowTitle("项目数据库连接"); dialog.resize(520,400);
    dialog.setStyleSheet(styleSheet());
    auto* layout = new QVBoxLayout(&dialog);
    auto* help = new QLabel("SQLite 始终保存本机历史；MySQL 只作为当前学习阶段的可选远端副本。密码仅在内存使用，专用账号可用 Windows 加密保存。",&dialog);
    help->setWordWrap(true); layout->addWidget(help);
    auto* form = new QFormLayout; layout->addLayout(form);
    auto* host = new QLineEdit(mysqlSettings.host,&dialog); host->setObjectName("databaseHostEdit");
    auto* port = new QSpinBox(&dialog); port->setRange(1,65535); port->setValue(mysqlSettings.port);
    auto* user = new QLineEdit(mysqlSettings.user,&dialog); user->setObjectName("databaseUserEdit");
    auto* password = new QLineEdit(&dialog); password->setObjectName("databasePasswordEdit");
    password->setEchoMode(QLineEdit::Password); password->setPlaceholderText("留空使用本次已加载的加密凭据");
    form->addRow("地址",host); form->addRow("端口",port); form->addRow("项目库",new QLabel("frame_lab",&dialog));
    form->addRow("专用账号",user); form->addRow("密码",password);
    auto* message = new QLabel(&dialog); message->setWordWrap(true); message->setTextFormat(Qt::PlainText); layout->addWidget(message);
    auto* connectButton = new QPushButton("连接并同步本地历史",&dialog); connectButton->setObjectName("connectDatabaseButton"); layout->addWidget(connectButton);
    auto* offline = new QPushButton("本次仅使用本地 SQLite",&dialog); layout->addWidget(offline);
    connect(offline,&QPushButton::clicked,&dialog,[&] { mysqlHistory.useLocalOnly(); databaseButton->setText("数据库 · 本地 SQLite"); updateHistoryComparison(); dialog.accept(); });
    quint64 pendingRequest=0;
    connect(&mysqlHistory,&MySqlHistoryWorker::connectionFinished,&dialog,[&](quint64 request,bool success,bool,const QString& error) {
        if (request!=pendingRequest) return;
        connectButton->setEnabled(true); offline->setEnabled(true);
        if (success) dialog.accept(); else message->setText(error);
    });
    connect(connectButton,&QPushButton::clicked,&dialog,[&] {
        MySqlConnectionSettings candidate;
        candidate.host=host->text().trimmed(); candidate.port=port->value(); candidate.user=user->text().trimmed();
        candidate.password=password->text().isEmpty() && candidate.user==mysqlSettings.user ? mysqlSettings.password : password->text();
        // 先用新仓库验证，失败时不破坏原本仍有效的连接。
        message->setText("正在后台验证连接，界面仍可响应……");
        connectButton->setEnabled(false); offline->setEnabled(false);
        pendingRequest=mysqlHistory.connectDatabase(candidate,true);
    });
    dialog.exec();
}

void MainWindow::setupCaptureControls()
{
    playerFirstFrameDeadline.setSingleShot(true);
    playerFirstFrameDeadline.setInterval(15000);
    connect(&playerFirstFrameDeadline,&QTimer::timeout,this,[this] {
        if(!pendingPlayerRecord)return;
        pendingPlayerRecord=false; endCapture(); captureFailed=true;
        ui->captureHintLabel->setText("未收到游戏画面。请确认选中了游戏、游戏正在渲染且采集权限允许，再重试。");
        updateCaptureControls();
    });
    // 使用 itemData 表示来源，不依赖“第几个选项”；正式构建会移除开发模拟入口。
    ui->sourceModeCombo->setItemData(0,0);
    ui->sourceModeCombo->setItemData(1,1);
#ifndef FRAME_LAB_DEVELOPMENT_SIMULATION
    ui->sourceModeCombo->removeItem(0);
    ui->sourceModeCombo->hide();
    ui->pathLabel->hide(); ui->presentMonPathEdit->hide(); ui->browsePresentMonButton->hide();
#endif
    ui->captureHintLabel->setText(isPresentMonMode()
        ? "启动游戏后填写目标进程名并开始采集。报告会标注采集来源。"
        : "开发模拟用于界面和自动化测试。");
    // 优先查找随当前工程放置的工具，不硬编码开发者的磁盘盘符。
    ui->presentMonPathEdit->setText(bundledCapturePath());
    ui->processNameEdit->setText("FrameTestGame.exe");
#ifndef FRAME_LAB_DEVELOPMENT_SIMULATION
    ui->processNameEdit->clear();
    ui->processNameEdit->setPlaceholderText("选择正在运行的游戏，或在高级选项输入进程名");
#endif
    connect(ui->browsePresentMonButton, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, "选择 PresentMon", QString(), "程序 (*.exe)");
        if (!path.isEmpty()) ui->presentMonPathEdit->setText(path);
    });
    connect(ui->sourceModeCombo, &QComboBox::currentIndexChanged, this, [this] {
        realtimeTimer.stop();
        resetRealtimeData();
        captureFailed = false;
        ui->captureHintLabel->setToolTip(QString());
        ui->captureHintLabel->setText(isPresentMonMode()
            ? "启动游戏后填写目标进程名并开始采集。报告会标注采集来源。"
            : "开发模拟用于界面和自动化测试。");
#ifdef FRAME_LAB_DEVELOPMENT_SIMULATION
        if (!isPresentMonMode()) realtimeTimer.start(500);
#endif
        updateCaptureControls();
    });
    connect(ui->startCaptureButton, &QPushButton::clicked, this, [this] { beginCapture(); });
    connect(&presentMonSource, &PresentMonFrameSource::streamSelected, this, [this](const QString& description) {
        ui->captureHintLabel->setToolTip(description);
        statusBar()->showMessage("已固定游戏呈现流；详细信息可在采集提示中查看。", 5000);
    });
    connect(&presentMonSource, &PresentMonFrameSource::streamReplaced, this, [this] {
        if (!captureBusy || captureStopping) return;
        // 旧记录保留为中断报告，实时图和新报告从当前交换链重新积累数据。
        if (benchmarkRecorder.isRecording()) finishBenchmarkRecording(false, true);
        resetRealtimeData();
        updateCaptureControls();
    });
    connect(&presentMonSource, &PresentMonFrameSource::captureAuthorizationChanged, this, [this](bool waiting) {
        if (!pendingPlayerRecord) return;
        ui->captureHintLabel->setText(waiting ? "等待 Windows 采集授权，请在系统提示中确认。"
                                             : "采集已授权，正在连接游戏画面。 ");
        // 授权交互有单独的等待预算，不占用首帧超时；取消测试仍可立即收尾。
        playerFirstFrameDeadline.start(waiting ? 90000 : 15000);
        updateCaptureControls();
    });
    connect(ui->stopCaptureButton, &QPushButton::clicked, this, &MainWindow::endCapture);
    connect(&presentMonSource, &PresentMonFrameSource::frameReceived, this, [this](const FrameData& frame) {
        // 主动停止/换绑后的排空帧属于旧身份，不得再次填回已清空的悬浮指标。
        if (!captureBusy || captureStopping) return;
        if(pendingPlayerRecord && activeCaptureProcess.compare(playerTarget(), Qt::CaseInsensitive) == 0) {
            pendingPlayerRecord=false; playerFirstFrameDeadline.stop();
            updateCaptureControls(); startBenchmarkRecording();
        }
        acceptFrame(frame);
        updateCaptureControls();
    });
    connect(&presentMonSource, &PresentMonFrameSource::displayedFrameReceived, this, [this](const DisplayedFrame& frame) {
        if (!captureBusy || captureStopping) return;
        if (overlayController) overlayController->acceptDisplayedFrame(frame);
        if (!benchmarkRecorder.isRecording() || !recordingDisplayOriginMs) return;
        const double relativeMs = frame.timeMs - *recordingDisplayOriginMs;
        auto& frames = recordingEnvironment.displayFrames;
        if (!std::isfinite(relativeMs) || relativeMs < 0 || (!frames.empty() && relativeMs <= frames.back().timeMs)) return;
        if (frames.size() >= DisplayFrameLimits::MaximumSamples || relativeMs > DisplayFrameLimits::MaximumTimeMs) {
            recordingEnvironment.displaySamplesTruncated = true;
            return;
        }
        frames.push_back({relativeMs, frame.generated, frame.pcLatencyMs, frame.presentLatencyMs});
    });
    connect(&presentMonSource, &PresentMonFrameSource::captureError, this, [this](const QString& message) {
        pendingPlayerRecord=false; playerFirstFrameDeadline.stop();
        captureFailed = true;
        if (monitorOwnsCapture) failedMonitoringPid = activeCapturePid;
        // 面板只显示短摘要，完整诊断放在悬停提示中，避免长日志挤坏布局。
        QString summary = message.section('\n', 0, 0);
        summary.replace("PresentMon", "采集组件");
        if (message.contains("requires elevated privilege", Qt::CaseInsensitive))
            summary = QStringLiteral("后台采集权限不足；点击开始性能测试可请求 Windows 采集授权");
        if (message.contains("authorization cancelled", Qt::CaseInsensitive))
            summary = QStringLiteral("已取消 Windows 采集授权，可重新开始性能测试");
        ui->captureHintLabel->setText("采集错误：" + summary.left(80) + "（悬停查看详情）");
        ui->captureHintLabel->setToolTip(message);
        if (!presentMonSource.isCapturing()) captureBusy = false;
        updateCaptureControls();
    });
    connect(&presentMonSource, &PresentMonFrameSource::captureStopped, this, [this] {
        const bool restartTest = pendingPlayerRecord && captureStopping && !captureFailed && !closePending;
        pendingPlayerRecord=false; playerFirstFrameDeadline.stop();
        // 正常游戏退出与采集故障分开，未达标记录也会保留本地报告。
        if (benchmarkRecorder.isRecording()) finishBenchmarkRecording(
            !captureFailed && activeCapturePid && !GameWindowLocator::processRunning(activeCapturePid), true);
        captureBusy = false;
        captureStopping = false;
        updateCaptureControls();
        playerOwnsCapture=false;
        monitorOwnsCapture=false;
        activeCapturePid=0; activeCaptureProcess.clear();
        if (overlayController) { overlayController->setCaptureTarget({}, 0); overlayController->clearFrames(); }
        if (restartTest) QTimer::singleShot(0, this, &MainWindow::startPlayerTest);
        if (closePending) QTimer::singleShot(0, this, &QWidget::close);
    });
    updateCaptureControls();
}

bool MainWindow::isPresentMonMode() const
{
    return ui->sourceModeCombo->currentData().toInt()==1;
}

void MainWindow::resetRealtimeData()
{
    realtimeFrameBuffer.clear();
    if (overlayController) overlayController->clearFrames();
    ui->frameTimeChartWidget->clearFrames();
#ifdef FRAME_LAB_DEVELOPMENT_SIMULATION
    simulatedFrameSource = SimulatedFrameSource{};
#endif
    metricsRefreshClock.invalidate();
    ui->averageFpsValueLabel->setText("—");
    ui->frameTimeValueLabel->setText("— ms");
    ui->onePercentLowValueLabel->setText("—");
}

void MainWindow::beginCapture(const QString& targetName, quint32 targetPid)
{
    if (captureBusy || benchmarkRecorder.isRecording() || !isPresentMonMode()) return;
    const QString target = targetName.isEmpty() ? playerTarget() : targetName;
    // 用户不再填写组件路径；组件缺失时给可操作提示，不要求查找陌生 EXE。
#ifndef FRAME_LAB_DEVELOPMENT_SIMULATION
    if (!QFileInfo(ui->presentMonPathEdit->text()).isFile())
        ui->presentMonPathEdit->setText(bundledCapturePath());
#endif
    if (!QFileInfo(ui->presentMonPathEdit->text()).isFile() || target.trimmed().isEmpty()) {
        captureFailed = true;
        ui->captureHintLabel->setText(target.trimmed().isEmpty()
            ? "请先填写目标游戏进程名，例如 Game.exe。"
            : "内置采集组件缺失，请修复安装或重新下载完整程序包。");
        ui->captureHintLabel->setToolTip(QString());
        updateCaptureControls();
        return;
    }
    resetRealtimeData();
    captureBusy = true;
    captureStopping = false;
    captureFailed = false;
    ui->captureHintLabel->setToolTip(QString());
    ui->captureHintLabel->setText(pendingPlayerRecord
        ? "正在连接游戏，权限不足时将请求 Windows 采集授权。"
        : "等待游戏画面；后台监测权限不足时，可从性能测试请求采集授权。");
    updateCaptureControls();
    // 已运行的窗口固定到 PID，后续同名新进程不能混入；不存在窗口时保留等待启动能力。
    QSet<quint32> candidatePids;
    for(const auto& window:GameWindowLocator().visibleWindows())
        if(window.processName.compare(target.trimmed(),Qt::CaseInsensitive)==0)
            candidatePids.insert(window.processId);
    if(candidatePids.size()>1){
        captureBusy=false;captureFailed=true;
        ui->captureHintLabel->setText("检测到多个同名游戏实例，请关闭多余实例再启动采集。");
        updateCaptureControls();return;
    }
    activeCaptureProcess = target;
    activeCapturePid = targetPid ? targetPid : (candidatePids.isEmpty()
        ? GameWindowLocator::processIdForName(target) : *candidatePids.constBegin());
    if (overlayController) overlayController->setCaptureTarget(activeCaptureProcess, activeCapturePid);
    presentMonSource.startCapture(ui->presentMonPathEdit->text(), target, activeCapturePid, pendingPlayerRecord);
}

void MainWindow::refreshMonitoring()
{
    if (updatingMonitoring || closePending || !overlayController || !monitoringStatus) return;
#ifdef FRAME_LAB_RESIDENT_MONITORING_TEST_GUARD
    // 自动化默认不碰本机正在玩的游戏；专项测试显式开启并提供假采集器。
    if (!property("residentMonitoringTestEnabled").toBool()) return;
#endif
    updatingMonitoring = true;
    const bool enabled = overlayController->settings().enabled;
    const bool testing = benchmarkRecorder.isRecording() || pendingPlayerRecord;
    const auto detection = overlayController->monitoringDetection();
    const QString wanted = testing ? playerTarget() : detection.processName;
    const quint32 pid = testing ? GameWindowLocator::processIdForName(wanted) : detection.processId;
    if (captureBusy && !activeCapturePid && pid && activeCaptureProcess.compare(wanted, Qt::CaseInsensitive)==0) {
        activeCapturePid = pid;
        overlayController->setCaptureTarget(activeCaptureProcess, pid);
        if (pendingPlayerRecord) playerFirstFrameDeadline.start(15000);
    }
    if (captureBusy && enabled && activeCapturePid) monitorOwnsCapture = true;
    if (captureBusy && activeCapturePid && !GameWindowLocator::processRunning(activeCapturePid)) {
        if (benchmarkRecorder.isRecording()) finishBenchmarkRecording(true);
        if (!captureStopping) endCapture();
    }
    // 记录时锁住目标；切页/最小化/关闭监测总开关都不会打断性能测试。
    if (!captureStopping && !benchmarkRecorder.isRecording()) {
        if (captureBusy && monitorOwnsCapture && ((!enabled && !testing) || (pid && pid != activeCapturePid)))
            endCapture();
        else if (!captureBusy && (enabled || testing) && pid && pid != failedMonitoringPid
                 && GameWindowLocator::processRunning(pid) && isPresentMonMode()) {
            monitorOwnsCapture = enabled;
            beginCapture(wanted, pid);
            if (captureFailed) failedMonitoringPid = pid;
        }
    }
    const QString status = !enabled && !testing ? QStringLiteral("游戏监测已关闭；性能测试仍可独立使用")
        : captureFailed ? "监测需要处理：" + ui->captureHintLabel->text()
        : captureBusy ? QString("%1 · %2%3").arg(presentMonSource.hasRecentFrame() ? "正在监测" : "正在连接游戏",
            activeCaptureProcess, benchmarkRecorder.isRecording() ? " · 正在记录性能测试" : " · 不保存报告")
        : enabled ? QStringLiteral("监测已开启 · 等待游戏，无需手动启动采集")
        : QStringLiteral("游戏监测已关闭；性能测试仍可独立使用");
    if (monitoringStatus->text() != status) {
        monitoringStatus->setText(status);
        updateCaptureControls();
    }
    // 常驻监测摘要复用了采集错误文字，也要带上完整诊断，不能留下无效的悬停承诺。
    monitoringStatus->setToolTip(captureFailed ? ui->captureHintLabel->toolTip() : QString());
    updatingMonitoring = false;
}

void MainWindow::endCapture()
{
    if (!captureBusy || captureStopping) return;
    captureStopping = true;
    if (overlayController) overlayController->clearFrames();
    // 先停止记录形成快照；主动收尾帧由接收入口丢弃，不混入已完成记录或新目标指标。
    if (benchmarkRecorder.isRecording()) stopBenchmarkRecording();
    updateCaptureControls();
    presentMonSource.stopCapture();
}

void MainWindow::updateCaptureControls()
{
    const bool real = isPresentMonMode();
    const bool recording = benchmarkRecorder.isRecording() || finalizingBenchmark;
    const bool recentFrame = presentMonSource.hasRecentFrame();
    const bool environmentWaiting = pendingConfigurationStart || pendingEnvironmentRecording;
    const bool editable = !captureBusy && !recording && !environmentWaiting;
    ui->sourceModeCombo->setEnabled(editable);
    ui->processNameEdit->setEnabled(real && editable);
    ui->presentMonPathEdit->setEnabled(real && editable);
    ui->browsePresentMonButton->setEnabled(real && editable);
    ui->startCaptureButton->setEnabled(real && editable);
    ui->stopCaptureButton->setEnabled(captureBusy && !captureStopping);
    ui->startBenchmarkButton->setEnabled(!recording && !captureStopping && !environmentWaiting
        && (!real || (captureBusy && recentFrame && !captureFailed)));
    ui->stopBenchmarkButton->setEnabled(recording);
    ui->loadJsonButton->setEnabled(!recording && !environmentWaiting);
    ui->historyBrowseButton->setEnabled(!recording && !environmentWaiting);
    const QString stateText = !real ? "●  模拟数据" : captureStopping ? "◌  正在停止"
        : captureFailed ? "!  采集失败" : captureBusy ? (recentFrame ? "●  正在采集" : "◌  等待帧数据") : "○  真实采集 · 未启动";
    if (ui->captureStateLabel->text() != stateText) {
        ui->captureStateLabel->setText(stateText);
        ui->captureStateLabel->setStyleSheet(captureFailed ? "color: #a43c31; background: #fff0ea;" : QString());
    }
    emit playerStateChanged();
}

QString MainWindow::playerTarget() const { return ui->processNameEdit->text().trimmed(); }
QString MainWindow::playerState() const
{
    if(finalizingBenchmark)return QStringLiteral("正在分析完整测试结果");
    if(captureFailed)return ui->captureHintLabel->text();
    if(captureStopping)return "正在结束采集";
    if(benchmarkRecorder.isRecording())return ui->benchmarkProgressLabel->text();
    if(pendingConfigurationStart || pendingEnvironmentRecording)return "正在读取游戏配置，完成后开始测试";
    if(pendingPlayerRecord)return "正在连接游戏，等待第一帧后自动记录";
    if(captureBusy)return presentMonSource.hasRecentFrame() ? "实时监测中" : "等待游戏画面";
    return hasCompletedBenchmarkSession?"测试已完成，报告可查看；保存状态见通知":"选择游戏，开始一次测试";
}
void MainWindow::selectPlayerGame(const QString& process,const QString& title,const BenchmarkSession* previous)
{
    if(playerBusy())return;
    ui->processNameEdit->setText(process);
    auto environment=previous?*previous:environmentEditor->snapshot();
    {
        // 新游戏不能沿用上一款游戏的画质；硬件允许保留用户确认值。
        environment.resolution = "Unknown"; environment.graphicsPreset = "Unknown";
        environment.rayTracingKnown = false; environment.rayTracingEnabled = false;
        environment.rayTracingPreset = "Unknown"; environment.upscalingMethod = "Unknown";
        environment.upscalingQualityMode = "Unknown";
        environment.savedGameSettings.clear();
    }
    environment.gameName=title.trimmed(); environment.frames.clear();
    environmentEditor->setNewTestEnvironment(environment); updateEnvironmentSummary();
    {
        const auto target = GameWindowLocator().findBestMatch(process);
        environmentEditor->detectGameConfiguration(GameConfigurationDetector::processExecutable(target.processId));
    }
    emit playerStateChanged();
}
void MainWindow::startPlayerTest()
{
    if(closePending || pendingPlayerRecord || pendingConfigurationStart || pendingEnvironmentRecording
        || benchmarkRecorder.isRecording() || finalizingBenchmark)return;
    if(environmentEditor->isConfigurationPending()) {
        captureFailed=false;pendingConfigurationStart=true;updateCaptureControls();return;
    }
    if(playerTarget().isEmpty()) {captureFailed=true;ui->captureHintLabel->setText("请先选择正在运行的游戏。");updateCaptureControls();return;}
    if(BenchmarkHistoryStore::gameKey(environmentEditor->snapshot().gameName).isEmpty()) {
        captureFailed=true;ui->captureHintLabel->setText("请在测试环境中确认游戏名称，再开始测试。");updateCaptureControls();return;
    }
    // 一键流程只使用真实采集；开发模拟仍留在高级控制，不进入该入口。
    for(int i=0;i<ui->sourceModeCombo->count();++i) if(ui->sourceModeCombo->itemData(i).toInt()==1) ui->sourceModeCombo->setCurrentIndex(i);
    // 即使复用已有的采集，也等下一帧确认当前画面仍在输出，再显示录制计时。
    pendingPlayerRecord = true;
    playerOwnsCapture = !captureBusy || !monitorOwnsCapture;
    if(captureBusy && activeCaptureProcess.compare(playerTarget(), Qt::CaseInsensitive)!=0) {
        endCapture(); updateCaptureControls(); return;
    }
    if(!captureBusy)beginCapture();
    if(captureBusy && !captureFailed) {
        if (activeCapturePid) playerFirstFrameDeadline.start(15000);
    } else pendingPlayerRecord=false;
    updateCaptureControls();
}
void MainWindow::stopPlayerTest()
{
    pendingConfigurationStart=false;pendingEnvironmentRecording=false;
    pendingPlayerRecord=false;playerFirstFrameDeadline.stop();
    if(benchmarkRecorder.isRecording())stopBenchmarkRecording();
    if(playerOwnsCapture && (!overlayController || !overlayController->settings().enabled))endCapture();
    updateCaptureControls();
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    // 先把正在记录的帧组成完整快照，再让后台依次写入 SQLite 和可选 MySQL。
    if (benchmarkRecorder.isRecording()) stopBenchmarkRecording();
    closePending = true;
    pendingConfigurationStart=false;pendingEnvironmentRecording=false;
    monitoringTimer.stop();
    if (applicationShell) applicationShell->setEnabled(false);
    else ui->centralwidget->setEnabled(false);
    realtimeTimer.stop();
    if (overlayController) overlayController->stop();
    // 分析完成的回调会再次请求关闭；此时不能抢先关闭数据库丢失最终保存。
    if (finalizingBenchmark) {
        if (captureBusy) endCapture();
        event->ignore();
        return;
    }
    mysqlHistory.shutdown();
    if (captureBusy) {
        closePending = true;
        endCapture();
        event->ignore();
        return;
    }
    if (!mysqlHistory.isStopped()) {
        if (applicationShell) applicationShell->setEnabled(false);
        else ui->centralwidget->setEnabled(false);
        ui->statusbar->showMessage("正在完成后台保存并关闭，请稍候……");
        event->ignore(); return;
    }
    QMainWindow::closeEvent(event);
    if (event->isAccepted()) emit workspaceCloseReady();
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    // 普通尺寸变化合并重绘；原生拖边只立即提交新露出的地板。
    // 不调用 processEvents，避免数据库、采集或按钮回调在布局中间重入。
    if (interactiveWindowResize && !committingResizeFrame && isVisible()) {
        QScopedValueRollback<bool> guard(committingResizeFrame, true);
        if (layout()) layout()->activate();
        const QRegion exposed = QRegion(rect()) - QRegion(QRect(QPoint(), event->oldSize()));
        if (!exposed.isEmpty()) repaint(exposed);
#ifdef FRAME_LAB_RESIZE_EXPERIMENT
        setProperty("synchronousResizePaintCount", property("synchronousResizePaintCount").toInt() + 1);
#endif
        return;
    }
    // 客户区不仅新露出的条带改变：渐变、阴影和居中内容都依赖整个尺寸。
#ifdef FRAME_LAB_RESIZE_EXPERIMENT
    // 仅测试目标：对比 Qt 自动标脏和显式整窗标脏，不改变正式程序。
    if (qEnvironmentVariableIntValue("FRAME_LAB_RESIZE_STRATEGY") % 2 == 0) update();
#else
    update();
#endif
}

void MainWindow::applyNativeCornerPreference()
{
#ifdef Q_OS_WIN
    // 由 DWM 裁剪小圆角，不使用透明分层窗口；Qt 重建 HWND 后属性需要再次设置。
    // 最大化/贴靠时系统仍会自行取消圆角，恢复普通窗口后继续采用小圆角。
    using SetDwmAttribute = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static QLibrary dwm(QStringLiteral("dwmapi"));
    if (auto setAttribute = reinterpret_cast<SetDwmAttribute>(dwm.resolve("DwmSetWindowAttribute"))) {
        const DWORD round = 2; // DWMWCP_ROUND
        setAttribute(reinterpret_cast<HWND>(winId()), 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */,
                     &round, sizeof(round));
    }
#endif
}

void MainWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
    applyNativeCornerPreference();
}

void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) applyNativeCornerPreference();
}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    auto* msg = static_cast<MSG*>(message);
    if (msg->message == WM_ENTERSIZEMOVE) {
        interactiveWindowResize = true;
    } else if (msg->message == WM_EXITSIZEMOVE) {
        interactiveWindowResize = false;
        update();
    }
    if (msg->message == WM_SIZE && msg->wParam == SIZE_RESTORED
        && interactiveWindowResize && !committingResizeFrame && isVisible()) {
        // Windows 已改变客户区，但 Qt 的几何事件可能仍在队列中。
        // 先按实际客户区同步 QWidget 尺寸，使 backing store 在消息返回前就覆盖新区域。
        // 不消费 WM_SIZE：Qt 平台层仍需更新自身的窗口几何状态。
        RECT client{};
        if (GetClientRect(msg->hwnd, &client)) {
            const qreal scale = devicePixelRatioF();
            resize(qRound((client.right - client.left) / scale),
                   qRound((client.bottom - client.top) / scale));
        }
    }
    if (msg->message == WM_ERASEBKGND) {
#ifdef FRAME_LAB_RESIZE_EXPERIMENT
        // 测试专用计数：区分直接发消息的颜色测试与缩放过程中真正到达的擦除消息。
        setProperty("nativeBackdropPaintCount", property("nativeBackdropPaintCount").toInt() + 1);
#endif
        paintResizeBackdrop(reinterpret_cast<HDC>(msg->wParam), msg->hwnd);
        *result = 1;
        return true;
    }
    if (msg->message == WM_NCCALCSIZE && msg->wParam) {
        // 把系统标题栏区域交给 Qt 绘制；最大化时不覆盖任务栏。
        if (IsZoomed(msg->hwnd)) {
            MONITORINFO info{}; info.cbSize = sizeof(info);
            if (GetMonitorInfoW(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &info))
                reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam)->rgrc[0] = info.rcWork;
        }
        // 布局随宽高整体变化，旧客户区像素不能按左上角复制到新画面。
        // 横向、纵向和斜向缩放均重绘完整区域，避免旧背景与新控件形成撕裂条带。
#ifdef FRAME_LAB_RESIZE_EXPERIMENT
        // 仅 A/B 测试：2/3 取消 Windows 强制整窗失效，观察旧像素风险。
        *result = qEnvironmentVariableIntValue("FRAME_LAB_RESIZE_STRATEGY") >= 2 ? 0 : WVR_REDRAW;
#else
        *result = WVR_REDRAW;
#endif
        return true;
    }
    if (msg->message == WM_NCACTIVATE) {
        // 保留激活状态处理，但不让 DefWindowProc 补画原来的系统标题栏。
        *result = DefWindowProcW(msg->hwnd, msg->message, msg->wParam, -1);
        return true;
    }
    if (msg->message == WM_NCHITTEST) {
        RECT rect{}; GetWindowRect(msg->hwnd, &rect);
        const POINT screen{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
        const int border = qRound(7 * devicePixelRatioF());
        if (!isMaximized()) {
            const bool left = screen.x < rect.left + border, right = screen.x >= rect.right - border;
            const bool top = screen.y < rect.top + border, bottom = screen.y >= rect.bottom - border;
            const int edge = top ? (left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP)
                           : bottom ? (left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM)
                           : left ? HTLEFT : right ? HTRIGHT : HTCLIENT;
            if (edge != HTCLIENT) { *result = edge; return true; }
        }
        POINT client = screen; ScreenToClient(msg->hwnd, &client);
        const QPoint point(qRound(client.x / devicePixelRatioF()), qRound(client.y / devicePixelRatioF()));
        if (windowTitleBar && windowTitleBar->geometry().contains(point)) {
            auto* child = windowTitleBar->childAt(windowTitleBar->mapFrom(this, point));
            if (!qobject_cast<QPushButton*>(child)) {
                // 原生标题命中允许系统负责拖动、双击及贴靠，按钮仍由 Qt 处理。
                *result = HTCAPTION; return true;
            }
        }
    }
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::runAnalyzerTest()
{
    QString gameName = "Cyberpunk 2077";
    QString resolution = "1920x1080";

    MockGameProfileProvider profileProvider;
    GameProfile profile = profileProvider.getProfile(gameName);

    // 创建一个实时帧缓冲区。
    // 这里先设置为 50ms，是为了测试“旧帧自动删除”的效果。
    // 真实项目里以后会用默认的 5000ms，也就是最近 5 秒。
    RealtimeFrameBuffer frameBuffer(50.0);

    // 添加几帧测试数据。
    // 注意：FrameData 的第一个值是 frameIndex，也就是第几帧；
    // 第二个值是 frameTimeMs，也就是这一帧耗时多少毫秒。
    frameBuffer.addFrame({0, 16.0});
    frameBuffer.addFrame({1, 17.0});
    frameBuffer.addFrame({2, 18.0});
    frameBuffer.addFrame({3, 20.0});
    frameBuffer.addFrame({4, 50.0});

    // 从实时缓冲区里取出当前保留下来的帧数据。
    // 后面 BenchmarkSessionBuilder 会用这些 frames 生成测试记录。
    std::vector<FrameData> frames = frameBuffer.frames();

    qDebug() << "Realtime buffer frame count:" << frameBuffer.frameCount();

    BenchmarkSessionBuilder sessionBuilder;
    BenchmarkSession session = sessionBuilder.build(
        gameName,
        resolution,
        profile,
        frames
        );

//输出
{
    qDebug() << "===== Benchmark Session =====";
    qDebug() << "Game:" << session.gameName;
    qDebug() << "Resolution:" << session.resolution;
    qDebug() << "Ray Tracing Enabled:" << session.rayTracingEnabled;
    qDebug() << "Ray Tracing Preset:" << session.rayTracingPreset;
    qDebug() << "Upscaling Method:" << session.upscalingMethod;
    qDebug() << "Upscaling Quality:" << session.upscalingQualityMode;
    qDebug() << "CPU:" << session.cpuName;
    qDebug() << "GPU:" << session.gpuName;
    qDebug() << "Test Time:" << session.testTime.toString("yyyy-MM-dd hh:mm:ss");
    qDebug() << "Profile Source:" << profile.source;
    qDebug() << "Available Presets:" << profile.graphicsPresets;
    qDebug() << "Supports Ray Tracing:" << profile.supportsRayTracing;
    qDebug() << "RT Presets:" << profile.rayTracingPresets;
    qDebug() << "Upscaling Methods:" << profile.upscalingMethods;

    qDebug() << "----- Result -----";
    qDebug() << "Frame count:" << session.result.frameCount;
    qDebug() << "Average frame time:" << session.result.averageFrameTimeMs;
    qDebug() << "Average FPS:" << session.result.averageFps;
    qDebug() << "Min FPS:" << session.result.minFps;
    qDebug() << "Max FPS:" << session.result.maxFps;
    qDebug() << "P95 frame time:" << session.result.p95FrameTimeMs;
    qDebug() << "P99 frame time:" << session.result.p99FrameTimeMs;
    qDebug() << "1% Low FPS:" << session.result.onePercentLowFps;
    qDebug() << "0.1% Low FPS:" << session.result.zeroPointOnePercentLowFps;
}
//输出结束
}

#ifdef FRAME_LAB_DEVELOPMENT_SIMULATION
void MainWindow::startRealtimeSimulation(){

    /*
     * QTimer 每次 timeout，就会调用 generateSimulatedFrame。
     *
     * &QTimer::timeout：
     * 表示 QTimer 的“时间到了”信号。
     *
     * this：
     * 表示当前 MainWindow 对象。
     *
     * &MainWindow::generateSimulatedFrame：
     * 表示时间到了以后要执行的函数。
     */
    connect(&realtimeTimer,&QTimer::timeout,this,&MainWindow::generateSimulatedFrame);

    /*
     * 每 500ms 生成一帧测试数据。
     *
     * 真实游戏不是 500ms 一帧，这里只是为了方便你看输出。
     * 如果设成 16ms，输出会刷太快，看不清。
     */
    realtimeTimer.start(500);
}

void MainWindow::generateSimulatedFrame(){

    /*
     * 让独立的模拟数据源生成下一帧。
     *
     * MainWindow 不再负责：
     * 1. 管理模拟帧序号
     * 2. 决定普通帧和卡顿帧的帧时间
     */
    const FrameData frame =
        simulatedFrameSource.nextFrame();
    acceptFrame(frame);
}
#endif

void MainWindow::acceptFrame(const FrameData& frame)
{

    /*
     * 把这一帧加入实时缓冲区。
     *
     * RealtimeFrameBuffer 会自动删除太旧的帧。
     * 你的实现里是根据 currentDurationMs 和 frameTimeMs 来判断的。
     */
    realtimeFrameBuffer.addFrame(frame);
    if (overlayController) overlayController->acceptFrame(frame);

    /*
     * 将同一帧发送给实时帧时间曲线。
     *
     * 曲线控件只负责显示，
     * 不负责生成、记录或分析帧数据。
     */
    if (benchmarkRecorder.isRecording()) {
        FrameData curveFrame = frame;
        if (frame.presentTimeMs >= 0) {
            if (!recordingDisplayOriginMs) recordingDisplayOriginMs = frame.presentTimeMs - frame.frameTimeMs;
            curveFrame.presentTimeMs -= *recordingDisplayOriginMs;
        }
        ui->frameTimeChartWidget->addFrame(curveFrame,!quickWorkspace);
    }

    /*
     * 同一帧也交给完整测试记录器。
     *
     * 如果当前没有开始 Benchmark，
     * BenchmarkRecorder 会自动忽略这一帧。
     */
    // 监测可能已运行很久，测试自己的序号从0开始，不携带此前未记录的帧。
    FrameData recordedFrame = frame;
    recordedFrame.frameIndex = benchmarkRecorder.frameCount();
    benchmarkRecorder.addFrame(recordedFrame);
    BenchmarkRunProgress runProgress;
    const bool standardRunActive = benchmarkRecorder.isRecording();
    if (standardRunActive) {
        const auto elapsed=recordingWallClock.elapsed();
        maximumRecordedGapMs=qMax(maximumRecordedGapMs,double(elapsed-previousRecordedFrameMs));
        previousRecordedFrameMs=elapsed;
        runProgress = benchmarkRunController.observeFrame(frame);
        if(benchmarkRecorder.atCapacity()) {
            finishBenchmarkRecording(false,true);
            ui->statusbar->showMessage("已达到记录容量上限，安全结束本次测试。");return;
        }
        // 达到门槛只说明可以提交，继续记录直到游戏退出或用户提前结束。
    }
    // 每帧仍完整进入记录器与曲线；统计/文字最多每 100ms 刷新一次，降低高帧率时开销。
    if (metricsRefreshClock.isValid() && metricsRefreshClock.elapsed() < 100) return;
    metricsRefreshClock.start();

    /*
    * 只有正在记录 Benchmark 时，
    * 才需要不断更新完整测试的帧数。
    */
    if (standardRunActive) updateBenchmarkProgress(runProgress);

    /*
     * 获取当前缓冲区中的帧数据。
     */
    std::vector<FrameData> frames = realtimeFrameBuffer.frames();

    /*
     * 分析最近几秒的帧数据。
     *
     * BenchmarkAnalyzer 已经支持 analyze(std::vector<FrameData>)，
     * 它会提取每个 FrameData 里的 frameTimeMs 再分析。
     */
    BenchmarkAnalyzer analyzer;
    BenchmarkResult result = analyzer.analyze(frames);

    /*
     * 输出实时结果。
     */
    // 真实采集可能每秒数百帧，只在慢速模拟模式输出调试信息。
#ifdef FRAME_LAB_DEVELOPMENT_SIMULATION
    if (!isPresentMonMode()) {
    qDebug() << "===== Realtime Simulation =====";
    qDebug() << "Buffer Frame Count:" << realtimeFrameBuffer.frameCount();
    qDebug() << "Current Frame Index:" << frame.frameIndex;
    qDebug() << "Current Frame Time:" << frame.frameTimeMs;

    qDebug() << "Average FPS:" << result.averageFps;
    qDebug() << "1% Low FPS:" << result.onePercentLowFps;
    qDebug() << "P95 Frame Time:" << result.p95FrameTimeMs;
    }
#endif

    /*
     * 把实时分析结果显示到窗口上的 QLabel。
     *
     * QString::number(value, 'f', 2)：
     * 把数字转换成字符串，并保留两位小数。
     */
    ui->averageFpsValueLabel->setText(
        QString::number(result.averageFps, 'f', 2)
        );

    ui->frameTimeValueLabel->setText(
        QString::number(frame.frameTimeMs, 'f', 2) + " ms"
        );

    ui->onePercentLowValueLabel->setText(
        QString::number(result.onePercentLowFps, 'f', 2)
        );
}

QVariantMap MainWindow::benchmarkDisplayTrend(const QVariantMap& original) const
{
    if (original.value("xUnit").toString() != QStringLiteral("秒")) return {};
    const double left = original.value("left").toDouble(), right = original.value("right").toDouble();
    if (right <= left) return {};
    const auto& frames = benchmarkRecorder.isRecording() ? recordingEnvironment.displayFrames
        : completedBenchmarkSession.displayFrames;
    return DisplayedFrameTrend::curve(frames, left, right, right);
}

void MainWindow::exportCurrentSessionToCsv(){

    /*
     * 正在记录时不应该导出，
     * 避免导出的数据仍在持续变化。
     */
    if (benchmarkRecorder.isRecording()) {
        QMessageBox::warning(
            this,
            "无法导出",
            "请先停止当前 Benchmark 测试。"
            );
        return;
    }

    /*
     * 只有已经成功完成并构建 Session 的测试
     * 才能进行导出。
     */
    if (!hasCompletedBenchmarkSession) {
        QMessageBox::warning(
            this,
            "无法导出",
            "当前还没有完成的 Benchmark 数据。"
            );
        return;
    }

    /*
     * 让用户选择保存位置。
     *
     * benchmark.csv 是默认文件名；
     * CSV 文件 (*.csv) 是文件类型过滤器。
     */

    QString filePath = QFileDialog::getSaveFileName(
        this,
        "导出 Benchmark CSV",
        "benchmark.csv",
        "CSV 文件 (*.csv)"
        );

    /*
     * 用户点击取消时，filePath为空。
     * 直接结束函数，不显示错误。
     */

    if(filePath.isEmpty()){
        return;
    }

    /*
     * 如果用户没有输入.csv后缀，
     * 程序自动补充。
     */
    if(!filePath.endsWith(".csv",Qt::CaseInsensitive)){
        filePath+=".csv";
    }

    /*
     * 调用已经完成的CSV导出器。
     */
    BenchmarkCsvExporter csvExporter;

    const bool exportSucceeded =
        csvExporter.exportSession(completedBenchmarkSession,filePath);

    if(exportSucceeded){
        QMessageBox::information(
            this,
            "导出成功",
            "Benchmark数据已经成功导出。"
            );
    }
    else{
        QMessageBox::critical(
            this,
            "导出失败",
            "无法写入指定的CSV文件，请检查保存位置。"
            );
    }
}

void MainWindow::exportCurrentSessionToJson(){

    /*
     * 正在记录时不允许导出，
     * 避免保存仍在变化的测试数据。
     */
    if(benchmarkRecorder.isRecording()){
        QMessageBox::warning(
            this,
            "无法导出",
            "请先停止当前 Benchmark 测试。"
            );
        return;
    }

    /*
     * 没有已经完成的 Session 时，
     * 不允许创建空 JSON 文件。
     */
    if(!hasCompletedBenchmarkSession){
        QMessageBox::warning(
            this,
            "无法导出",
            "当前还没有完成的 Benchmark 数据。"
            );
        return;
    }

    /*
     * 让用户选择 JSON 文件的保存位置。
     */
    QString filePath = QFileDialog::getSaveFileName(
        this,
        "导出 Benchmark JSON",
        "benchmark.json",
        "JSON 文件 (*.json)"
        );

    /*
     * 用户取消保存时直接结束。
     */
    if(filePath.isEmpty()){
        return;
    }

    /*
     * 用户没有输入 .json 后缀时，
     * 自动补充文件扩展名。
     */
    if(!filePath.endsWith(
            ".json",
            Qt::CaseInsensitive)){
        filePath+=".json";
    }

    /*
     * JSON 与 CSV 导出同一个
     * completedBenchmarkSession。
     */
    BenchmarkJsonExporter jsonExporter;

    const bool exportSucceeded =
        jsonExporter.exportSession(
        completedBenchmarkSession,
        filePath);

    if(exportSucceeded){
        QMessageBox::information(
            this,
            "导出成功",
            "Benchmark 数据已经成功导出为 JSON。"
            );
    }
    else {
        QMessageBox::critical(
            this,
            "导出失败",
            "无法写入指定的 JSON 文件，请检查保存位置。"
            );
    }
}

void MainWindow::loadSessionFromJson(){

    /*
     * 正在记录 Benchmark 时不允许加载，
     * 避免当前测试状态和加载的数据发生冲突。
     */
    if(benchmarkRecorder.isRecording()){
        QMessageBox::warning(
            this,
            "无法加载",
            "请先停止当前 Benchmark 测试。"
            );
        return;
    }

    /*
     * 让用户选择一个 JSON 文件。
     */
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        "加载 Benchmark JSON",
        QString(),
        "JSON 文件 (*.json)"
        );

    /*
     * 用户点击取消时直接结束，
     * 不需要显示错误信息。
     */

    if(filePath.isEmpty()){
        return;
    }

    /*
     * 先使用临时 Session 接收加载结果。
     *
     * 这样即使加载失败，
     * 当前已经完成的 Session 也不会被破坏。
     */

    BenchmarkSession loadSession;
    BenchmarkJsonLoader jsonloader;

    const bool loadSucceeded =
        jsonloader.loadExportedSession(
        filePath,
        loadSession
        );

    /*
     * 文件不存在、JSON 格式错误或数据无效时，
     * Loader 会返回 false。
     */

    if(!loadSucceeded){
        QMessageBox::critical(
            this,
            "加载失败",
            "无法加载该 JSON 文件，请检查文件内容是否有效。"
            );
        return;
    }

    applyLoadedSession(loadSession);
    QMessageBox::information(this,"加载成功","Benchmark JSON 已经成功加载。");
}

void MainWindow::showHistoryBrowser()
{
    if (benchmarkRecorder.isRecording() || closePending) return;
    BenchmarkHistoryDialog dialog(mysqlHistory,historyStore.directory(),this);
    if (dialog.exec()==QDialog::Accepted && !closePending)
        applyLoadedSession(dialog.selectedSession());
}

void MainWindow::applyLoadedSession(const BenchmarkSession& loadSession)
{
    /*
     * 只有完整加载成功后，
     * 才替换 MainWindow 当前保存的 Session。
     */

    completedBenchmarkSession = loadSession;
    completedRunContext.clear();
    environmentEditor->setSession(loadSession);
    updateEnvironmentSummary();
    hasCompletedBenchmarkSession = true;

    /*
     * 加载完成的 Session 可以继续导出。
     */
    ui->exportCsvButton->setEnabled(true);
    ui->exportJsonButton->setEnabled(true);

    /*
     * 读取刚刚加载完成的分析结果。
     *
     * 使用 const 引用，
     * 避免复制一份 BenchmarkResult。
     */
    const BenchmarkResult& result =
        completedBenchmarkSession.result;

    /*
     * 将加载得到的全部核心指标显示到结果面板中。
     * 这与刚完成一次测试时使用同一套排版，不再维护两份文字模板。
     */

    const BenchmarkEvaluation evaluation=BenchmarkProtocol::evaluate(completedBenchmarkSession);
    const double loadedDurationRatio = qMin(1.0,
        evaluation.durationMs / BenchmarkProtocol::MinimumDurationMs);
    const double loadedFrameRatio = qMin(1.0,
        static_cast<double>(result.frameCount) / BenchmarkProtocol::MinimumFrameCount);
    ui->benchmarkProgressBar->setValue(static_cast<int>(qMin(loadedDurationRatio, loadedFrameRatio) * 100.0));
    ui->benchmarkProgressLabel->setText(
        QString("已加载记录 · %1 秒 · %2 个有效帧")
            .arg(evaluation.durationMs / 1000.0, 0, 'f', 1)
            .arg(result.frameCount));
    showBenchmarkResult(evaluation);

    ui->statusbar->showMessage(
        QString("测试加载成功：共 %1 帧；%2。")
            .arg(completedBenchmarkSession.result.frameCount)
            .arg(benchmarkTrustLabel(completedBenchmarkSession.dataSource,
                                     completedBenchmarkSession.importedRecord))
        );
    // 导入记录同样进入本地历史库，内容去重，不污染当前测试的基准。
    updateHistoryComparison(true);
    refreshHomeHistory();











}

void MainWindow::showBenchmarkResult(const BenchmarkEvaluation& evaluation,
                                     const QString& finishReason)
{
    // 两个完成入口只传入展示上下文，指标始终来自已冻结的完整 Session。
    resultView->setResult(completedBenchmarkSession, evaluation, finishReason);
    ui->benchmarkResultLabel->hide();
    resultView->show();
    emit playerResultChanged();
    ui->resultScrollArea->verticalScrollBar()->setValue(0);
}

void MainWindow::startBenchmarkRecording(){
    if (!ui->startBenchmarkButton->isEnabled() || finalizingBenchmark) return;
    if (isPresentMonMode() && !presentMonSource.hasRecentFrame()) return;
    // 第一帧先到时也等待同一轮异步配置；完整会话只冻结一次，后续文件变化用于下一场。
    if(environmentEditor->isConfigurationPending()) {
        pendingEnvironmentRecording=true;updateCaptureControls();return;
    }
    if (applicationShell) applicationShell->setCurrentPage(ApplicationShell::Page::GameTest);
    recordingEnvironment = environmentEditor->snapshot();
    recordingDisplayOriginMs.reset();
    recordingEnvironment.displayFrames.clear();recordingEnvironment.displaySamplesTruncated=false;
    recordingEnvironment.environmentSnapshot=BenchmarkEnvironmentSnapshot::capture(recordingEnvironment,activeCapturePid);
    recordingWallClock.start();previousRecordedFrameMs=0;maximumRecordedGapMs=0;
    recordingRunContext=BenchmarkRunContext::normalized({{"group",draftRunGroup},{"notes",draftRunNotes}});
    recordingForeground=recordingMinimized=recordingPower=-1;recordingPid=activeCapturePid;
    recordingWindow=GameWindowLocator().findBestMatch(playerTarget()).nativeHandle;
    recordingEventTimer.start();

    recordingEnvironment.captureWallDurationMs=-1;
    recordingEnvironment.maximumFrameGapMs=0;
    recordingEnvironment.hardwareSeries.clear();recordingEnvironment.hardwareSamplesTruncated=false;
    hardwareRecorder.clear();recordingHardwarePlots.clear();
    // 来源与版本由程序写入，不能由测试环境编辑器伪造。
    recordingEnvironment.dataSource=isPresentMonMode()
        ? BenchmarkDataSource::PresentMon
        : BenchmarkDataSource::DevelopmentSimulation;
    recordingEnvironment.formatVersion=BenchmarkFormat::CurrentSchemaVersion;
    recordingEnvironment.clientVersion=BenchmarkFormat::ClientVersion;
    recordingEnvironment.analyzerVersion=BenchmarkFormat::AnalyzerVersion;
    recordingEnvironment.importedRecord=false;
    BenchmarkProtocol::stampCurrent(recordingEnvironment);

    /*
     * 新测试开始后，上一次完成的 Session
     * 已经不再代表当前测试。
     */
    hasCompletedBenchmarkSession = false;
    updateHistoryComparison();

    /*
     * 开始一次全新的测试。
     *
     * BenchmarkRecorder 会自动清空
     * 上一次测试留下的帧数据。
     */
    benchmarkRecorder.startRecording();
    if(overlayController)overlayController->setBenchmarkRecording(true);
    ui->frameTimeChartWidget->clearFrames();
    benchmarkRunController.start();
    appendRecordingEvent("record_start","开始录制");pollRecordingEvents();
    updateBenchmarkProgress(benchmarkRunController.progress());

    /*
     * 新测试开始后，旧结果已经不再代表当前测试，
     * 因此先显示正在记录的提示。
     */
    ui->benchmarkResultLabel->setText(
        "正在记录 Benchmark..."
        );
    resultView->hide();
    ui->benchmarkResultLabel->show();

    ui->statusbar->showMessage(
        "正在记录 Benchmark：0 帧"
        );

    /*
     * 记录期间不允许再次开始，
     * 但允许用户停止当前测试。
     *
     * 记录尚未结束时先禁止导出，
     * 避免导出一份仍在变化的数据。
     */
    ui->startBenchmarkButton->setEnabled(false);
    ui->stopBenchmarkButton->setEnabled(true);
    ui->exportCsvButton->setEnabled(false);
    ui->exportJsonButton->setEnabled(false);

    qDebug() << "Benchmark recording started.";
    updateCaptureControls();
}

void MainWindow::stopBenchmarkRecording(){

    finishBenchmarkRecording(false);
}

void MainWindow::updateBenchmarkProgress(const BenchmarkRunProgress& progress)
{
    ui->benchmarkProgressBar->setValue(progress.progressPercent);
    if (progress.readyToComplete) {
        ui->benchmarkProgressLabel->setText(
            QString("参考采样量已达到 · %1 秒 · %2 个有效帧 · 游戏退出后自动生成报告")
                .arg(progress.durationMs / 1000.0, 0, 'f', 1)
                .arg(progress.validFrameCount));
        emit playerStateChanged();
        return;
    }

    if (progress.remainingDurationMs > 0.0) {
        ui->benchmarkProgressLabel->setText(
            QString("标准测试进行中 · 剩余 %1 秒 · 有效帧 %2/%3")
                .arg(progress.remainingDurationMs / 1000.0, 0, 'f', 1)
                .arg(progress.validFrameCount)
                .arg(BenchmarkProtocol::MinimumFrameCount));
    } else {
        ui->benchmarkProgressLabel->setText(
            QString("时长已达标 · 还需 %1 个有效帧")
                .arg(progress.remainingFrameCount));
    }
    ui->statusbar->showMessage(ui->benchmarkProgressLabel->text());
    emit playerStateChanged();
}

bool MainWindow::playerRecordingStalled() const
{
    return benchmarkRecorder.isRecording() && isPresentMonMode() && recordingWallClock.isValid()
        && recordingWallClock.elapsed() - previousRecordedFrameMs >= 3000;
}

void MainWindow::checkRecordingFrameStall()
{
    if (!playerRecordingStalled() || !captureBusy || captureStopping
        || !activeCapturePid || !GameWindowLocator::processRunning(activeCapturePid)) return;
    const auto elapsed = recordingWallClock.elapsed() - previousRecordedFrameMs;
    // 切出或最小化可能正常暂停呈现，给窗口恢复更长的时间。
    const bool foreground = recordingForeground == 1 && recordingMinimized == 0;
    const int timeoutMs = foreground ? 8000 : 20000;
    if (elapsed >= timeoutMs) {
        appendRecordingEvent("capture_stall", "持续未收到游戏帧");
        finishBenchmarkRecording(false, true);
        if (!monitorOwnsCapture) endCapture();
        return;
    }
    const QString message = QString("游戏画面暂未更新 · 已等待 %1 秒 · 已录帧会保留").arg(elapsed / 1000);
    ui->benchmarkProgressLabel->setText(message);
    ui->statusbar->showMessage(message);
    emit playerStateChanged();
}

void MainWindow::finishBenchmarkRecording(bool automatically, bool captureInterrupted){

    if (!benchmarkRecorder.isRecording()) return;

    /*
     * 停止记录，但保留已经记录的帧。
     */
    pollRecordingEvents();
    appendRecordingEvent(captureInterrupted?"capture_interrupted":"record_stop",captureInterrupted?"采集中断":automatically?"游戏退出，结束录制":"结束录制");
    recordingEventTimer.stop();
    completedRunContext=BenchmarkRunContext::normalized(recordingRunContext);
    benchmarkRecorder.stopRecording();
    if(overlayController)overlayController->setBenchmarkRecording(false);
    recordingEnvironment.hardwareSamplesTruncated=hardwareRecorder.isTruncated();
    recordingEnvironment.hardwareSeries=hardwareRecorder.take();
    recordingEnvironment.captureWallDurationMs=double(recordingWallClock.elapsed());
    recordingEnvironment.maximumFrameGapMs=qMax(maximumRecordedGapMs,
        recordingEnvironment.captureWallDurationMs-double(previousRecordedFrameMs));
    benchmarkRunController.stop();
    const BenchmarkRunProgress finalProgress = benchmarkRunController.progress();
    ui->benchmarkProgressBar->setValue(finalProgress.progressPercent);
    const QString finishReason = automatically
        ? QStringLiteral("游戏退出，自动结束测试")
        : captureInterrupted
            ? QStringLiteral("采集中断，测试提前结束")
            : QStringLiteral("用户手动提前结束");
    ui->benchmarkProgressLabel->setText(
        QString("%1 · %2 秒 · %3 个有效帧")
            .arg(finishReason)
            .arg(finalProgress.durationMs / 1000.0, 0, 'f', 1)
            .arg(finalProgress.validFrameCount));

    /*
     * 停止后完成分析才可以开始下一次测试，避免结果回调覆盖新测试。
     */
    ui->startBenchmarkButton->setEnabled(false);
    ui->stopBenchmarkButton->setEnabled(false);

    /*
     * 至少记录到一帧时才允许导出。
     *
     * 如果用户开始后立即停止，
     * 可能还没有等到 QTimer 生成第一帧。
     */
    const int recordedFrameCount =
        benchmarkRecorder.frameCount();

    ui->exportCsvButton->setEnabled(
        false
        );

    ui->exportJsonButton->setEnabled(
        false
        );

    /*
    * 告诉用户本次测试是否成功记录到数据。
    */
    if (recordedFrameCount > 0) {
        ui->statusbar->showMessage(
            QString("%1：共 %2 帧，正在后台分析。")
                .arg(finishReason)
                .arg(recordedFrameCount)
            );

    /*
     * 获取本次完整测试记录的所有帧。
     *
     * 注意这里使用的是 BenchmarkRecorder，
     * 不是只保存最近几秒的 RealtimeFrameBuffer。
     */
        std::vector<FrameData> completedFrames =
            benchmarkRecorder.takeFrames();

    /*
     * 游戏设置来自记录开始时冻结的环境快照，
     * 不使用模拟 Profile 推测真实游戏设置。
     */

    /*
     * 停止测试时只构建一次完整 Session。
     *
     * 后面的结果显示和 CSV 导出
     * 都使用这个成员变量。
     */
        finalizingBenchmark = true;
        benchmarkFinalizer.finish(this, recordingEnvironment, std::move(completedFrames),
            [this, finishReason](std::shared_ptr<BenchmarkFinalizer::Result> result) {
                finalizingBenchmark = false;
                if (result->error.isEmpty()) {
                    completedBenchmarkSession = std::move(result->session);
                    hasCompletedBenchmarkSession = true;
                    ui->exportCsvButton->setEnabled(true);
                    ui->exportJsonButton->setEnabled(true);
                    showBenchmarkResult(result->evaluation, finishReason);
                    updateHistoryComparison(true);
                } else {
                    hasCompletedBenchmarkSession = false;
                    ui->statusbar->showMessage(result->error);
                }
                ui->startBenchmarkButton->setEnabled(!closePending);
                updateCaptureControls();
                emit playerStateChanged();
                if (closePending) QTimer::singleShot(0, this, &QWidget::close);
            });

    /*
     * 结果面板内部使用 const 引用读取分析结果，
     * 不为界面展示再复制一份 BenchmarkResult。
     */

    /*
     * 将全部核心指标送入共用结果面板。
     * 显示与 CSV、JSON 导出仍读取这同一份 completedBenchmarkSession。
     */
        // 上述显示工作在后台任务完成后执行，不在这里同步重新计算全部帧。
    }
    else {
        ui->startBenchmarkButton->setEnabled(true);
        hasCompletedBenchmarkSession = false;
        ui->statusbar->showMessage(
            "测试已结束，但没有记录到帧，请重新测试。"
            );

        ui->benchmarkResultLabel->setText(
            "本次测试没有记录到帧。"
            );
        resultView->hide();
        ui->benchmarkResultLabel->show();
    }

    qDebug() << "Benchmark recording stopped.";
    if (!finalizingBenchmark) updateHistoryComparison(false);
    qDebug() << "Recorded frame count:"
             << recordedFrameCount;
    if(playerOwnsCapture && captureBusy && !captureStopping
        && (!overlayController || !overlayController->settings().enabled)) endCapture();
    updateCaptureControls();
}

MainWindow::~MainWindow()
{
    // 子进程析构可能触发收尾信号，此时不再访问即将删除的 UI。
    presentMonSource.disconnect(this);
    mysqlHistory.disconnect(this);
    // 任务只排队回调，不等待 GUI，因此这里回收任务不会形成线程互等。
    benchmarkFinalizer.waitForDone();
    delete ui;
}

void MainWindow::appendRecordingEvent(const QString& kind,const QString& label)
{
    auto events=recordingRunContext.value("events").toList();if(events.size()>=4096)return;
    events.append(QVariantMap{{"seconds",recordingWallClock.elapsed()/1000.0},
        {"frameSeconds",benchmarkRunController.progress().durationMs/1000.0},{"kind",kind},{"label",label}});
    recordingRunContext["events"]=events;
}
void MainWindow::pollRecordingEvents()
{
    if(!benchmarkRecorder.isRecording())return;
#ifdef Q_OS_WIN
    if(recordingPid && recordingWindow && IsWindow(reinterpret_cast<HWND>(recordingWindow))) {
        DWORD foregroundPid=0;GetWindowThreadProcessId(GetForegroundWindow(),&foregroundPid);
        const int minimized=IsIconic(reinterpret_cast<HWND>(recordingWindow))!=FALSE;
        // 刚最小化时Windows可能短暂保留旧前台句柄；最小化游戏不应仍被记为前台。
        const int foreground=foregroundPid==recordingPid && !minimized;
        if(recordingForeground<0)appendRecordingEvent("initial_focus",foreground?"开始时游戏在前台":"开始时游戏不在前台");
        else if(foreground!=recordingForeground)appendRecordingEvent(foreground?"focus_gained":"focus_lost",foreground?"切回游戏":"切出游戏");
        if((recordingMinimized<0 && minimized) || (recordingMinimized>=0 && minimized!=recordingMinimized))appendRecordingEvent(minimized?"minimized":"restored",minimized?"游戏窗口最小化":"游戏窗口恢复");
        recordingForeground=foreground;recordingMinimized=minimized;
    }
    SYSTEM_POWER_STATUS power{};
    const int supply=GetSystemPowerStatus(&power)?int(power.ACLineStatus):255;
    if(recordingPower<0 || supply!=recordingPower)appendRecordingEvent(supply==1?"power_ac":supply==0?"power_battery":"power_unknown",supply==1?"外接电源":supply==0?"电池供电":"供电状态未知");
    recordingPower=supply;
#endif
}
