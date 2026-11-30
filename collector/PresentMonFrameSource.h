#pragma once

#include "PresentMonCsvParser.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QHash>
#include <QVector>

/*
 * PresentMonFrameSource
 *
 * 负责启动和管理 PresentMon 进程，
 * 接收标准输出并整理成完整的 CSV 行。
 *
 * 调用 PresentMonCsvParser 将数据行解析为 FrameData，
 * 并通过 frameReceived 信号发送解析成功的帧。
 *
 * CSV 字段解析和帧时间验证由解析器负责。
 * 本类不负责界面显示、性能分析或 Benchmark 记录。
 */

class PresentMonFrameSource:public QObject{
    Q_OBJECT

public:
    /*
     * parent 是 Qt 对象树中的父对象。
     *
     * MainWindow 未来创建本对象时传入 this，
     * Qt 会在 MainWindow 销毁时自动处理它。
     */
    explicit PresentMonFrameSource(
        QObject* parent = nullptr);
    // 对象销毁时回收仍在运行的子进程，避免后台遗留。
    ~PresentMonFrameSource() override;

    /*
     * 启动一次 PresentMon 采集。
     *
     * presentMonPath：PresentMon.exe 的完整路径。
     * targetProcessName：目标游戏进程名，例如 game.exe。
     */

    void startCapture(
        const QString& presentMonPath,
        const QString& targetProcessName, quint32 targetProcessId=0,
        bool allowCaptureElevation=false);

    /*
     * 停止当前采集。
     */
    void stopCapture();

    /*
     * 返回 PresentMon 是否仍在运行。
     */

    bool isCapturing() const;
    bool hasRecentFrame() const;
    // 诊断仅表明启发式选择，不宣称已证明目标游戏的主画面。
    QString selectedStreamDescription() const { return streamDescription; }

signals:
    /*
     * 每当成功解析到一帧数据时发出；是否真实取决于启动的数据源。
     */
    void frameReceived(
        const FrameData& frame);
    void displayedFrameReceived(const DisplayedFrame& frame);

    /*
     * PresentMon 无法启动、异常退出或输出异常时发出。
     */
    void captureError(
        const QString& message);

    /*
     * PresentMon 正常或异常结束时发出。
     */
    void captureStopped();
    void streamSelected(const QString& description);
    // 在新链第一帧之前通知记录端，避免两条交换链混进同一份报告。
    void streamReplaced();
    // 仅显式开始性能测试时允许请求 Windows 授权；后台监测不会弹出 UAC。
    void captureAuthorizationChanged(bool waiting);

private slots:
    /*
     * QProcess 有新的标准输出时调用。
     */
    void readAvailableOutput();

    /*
     * QProcess 出错时调用。
     */
    void handleProcessError(
        QProcess::ProcessError error);

    /*
     * PresentMon 进程结束时调用。
     */
    void handleProcessFinished(
        int exitCode,
        QProcess::ExitStatus exitStatus);

private:
    /*
     * 处理一整行 CSV。
     *
     * 第一行用于设置 CSV 标题，
     * 后续行则尝试解析为 FrameData。
     */
    void processCsvLine(
        const QString& csvLine);

    /*
     * 用于启动和管理 PresentMon.exe。
     */
    QProcess presentMonProcess;
    // 使用独立控制进程优雅停止本次命名 ETW 会话，避免 kill 遗留会话。
    QProcess stopProcess;
    QString captureSessionName;
    bool captureElevationAllowed = false;
    bool usingCaptureHost = false;
    quint32 captureTargetPid = 0;

    /*
     * 复用已经完成的 CSV 解析逻辑。
     */
    PresentMonCsvParser csvParser;

    /*
     * QProcess 一次收到的数据可能不是完整的一行，
     * 因此暂存尚未遇到换行符的部分。
     */
    QByteArray pendingOutput;
    // 使用读游标和分批消费，避免每解析一行都搬移整个剩余缓冲区。
    qsizetype outputOffset = 0;
    bool outputDrainScheduled = false;
    bool processEnded = false;
    int processExitCode = 0;
    QProcess::ExitStatus processExitStatus = QProcess::NormalExit;

    /*
     * 每次开始新采集时，
     * 第一行应当视为 CSV 标题。
     */
    bool waitingForHeader = true;

    // 超时后强制结束本对象启动的进程，不影响其他 PresentMon 实例。
    QTimer stopTimer;
    QByteArray diagnosticOutput;
    bool captureActive = false;
    bool stopRequested = false;
    bool errorReported = false;
    bool outputRejected = false;
    // 初次预热和同进程换链复用相同的预算，原链重新出帧就取消候选。
    struct ChainCandidate {
        double lastPresentMs = -1.0;
        int count = 0;
        qint64 lastSeenMs = 0;
    };
    QTimer streamWarmup;
    QElapsedTimer lastAcceptedFrame;
    QHash<QString, ChainCandidate> chainCandidates;
    QStringList warmupRows;
    qsizetype warmupBytes = 0;
    quint32 warmupPid = 0;
    QString selectedChain;
    QString streamDescription;
    // 原始帧标记与 PresentMon 的显示行出自同一 ETW 会话。
    bool reflexTiming = false;
    quint64 lastReflexId = 0;
    double lastReflexTime = -1.0;
    double reflexFrameIndex = 0.0;
    QVector<FrameData> pendingReflexFrames;
    bool processReflexLine(const QString& line);
    void publishReflexFrames();
    void clearStreamWarmup();
    void freezeStream();

    // 一次采集最多报告一个终止错误；message 为面向用户的诊断内容。
    void reportError(const QString& message);
    // 重置生命周期状态并发送一次 captureStopped；不负责解析剩余输出。
    void finishCapture();
    // 读取并截取 stderr 的末尾，用于失败时解释原因。
    void readDiagnosticOutput();
};
