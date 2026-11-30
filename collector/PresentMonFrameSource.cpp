#include "PresentMonFrameSource.h"
#include <QFileInfo>
#include <QUuid>
#include <QCoreApplication>
#include <QDebug>
#include <cmath>

namespace {
constexpr qint64 FrameStallMs = 2000;
constexpr qint64 CandidateSilenceMs = 750;
constexpr int MinimumReplacementFrames = 8;
}

/*
 * 创建数据源对象，并设置 Qt 父对象。
 *
 * 构造对象只做初始化。
 * 真正启动 PresentMon 将由 startCapture() 完成。
 */

PresentMonFrameSource::PresentMonFrameSource(
    QObject* parent):QObject(parent)
{
    presentMonProcess.setProcessChannelMode(QProcess::SeparateChannels);
    connect(&presentMonProcess, &QProcess::readyReadStandardOutput,
            this, &PresentMonFrameSource::readAvailableOutput);
    connect(&presentMonProcess, &QProcess::readyReadStandardError,
            this, &PresentMonFrameSource::readDiagnosticOutput);
    connect(&presentMonProcess, &QProcess::errorOccurred,
            this, &PresentMonFrameSource::handleProcessError);
    connect(&presentMonProcess, &QProcess::finished,
            this, &PresentMonFrameSource::handleProcessFinished);
    // 两个子进程都结束后才通知外部可重新采集，避免下一次启动与控制进程竞态。
    connect(&stopProcess, &QProcess::finished, this, [this] {
        if (!isCapturing()) finishCapture();
    });
    connect(&stopProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (!isCapturing()) finishCapture();
    });
    stopTimer.setSingleShot(true);
    streamWarmup.setSingleShot(true);
    streamWarmup.setInterval(1500);
    connect(&streamWarmup, &QTimer::timeout, this, &PresentMonFrameSource::freezeStream);
    stopTimer.setInterval(3000);
    connect(&stopTimer, &QTimer::timeout, this, [this] {
        if (stopProcess.state() != QProcess::NotRunning) stopProcess.kill();
        if (isCapturing()) presentMonProcess.kill();
    });
}

PresentMonFrameSource::~PresentMonFrameSource()
{
    // 析构时不再向外发信号；只清理自己拥有的子进程。
    presentMonProcess.disconnect(this);
    if (isCapturing()) {
        stopCapture();
        // 析构阶段允许有限等待控制进程完成 ETW 清理。
        if (stopProcess.state() != QProcess::NotRunning) stopProcess.waitForFinished(1500);
        if (!presentMonProcess.waitForFinished(usingCaptureHost ? 5500 : 1500)) {
            presentMonProcess.kill();
            presentMonProcess.waitForFinished(1000);
        }
    }
    if (stopProcess.state() != QProcess::NotRunning) {
        stopProcess.kill();
        stopProcess.waitForFinished(1000);
    }
}

void PresentMonFrameSource::startCapture(
    const QString& presentMonPath, const QString& targetProcessName, quint32 targetProcessId,
    bool allowCaptureElevation)
{
    // 包括收尾阶段，拒绝重复启动，避免重置仍在使用的解析状态。
    if (captureActive || isCapturing() || stopProcess.state() != QProcess::NotRunning) {
        emit captureError(QStringLiteral("采集尚未结束，请勿重复启动。"));
        return;
    }
    const QFileInfo executable(presentMonPath);
    if (!executable.isAbsolute() || !executable.isFile()
        || targetProcessName.trimmed().isEmpty()) {
        emit captureError(QStringLiteral("请提供有效的 PresentMon 完整文件路径和目标进程名。"));
        return;
    }
    pendingOutput.clear();
    outputOffset = 0;
    processEnded = false;
    diagnosticOutput.clear();
    csvParser = PresentMonCsvParser{};
    csvParser.setTargetProcess(targetProcessId);
    clearStreamWarmup();
    lastAcceptedFrame.invalidate();
    warmupPid = targetProcessId;
    selectedChain.clear();
    streamDescription.clear();
    reflexTiming = false;
    lastReflexId = 0;
    lastReflexTime = -1.0;
    reflexFrameIndex = 0.0;
    pendingReflexFrames.clear();
    waitingForHeader = true;
    stopRequested = false;
    errorReported = false;
    outputRejected = false;
    captureActive = true;
    usingCaptureHost = false;
    captureTargetPid = targetProcessId;
    // 提权助手只适配固定部署的组件，不把开发界面选择的任意 EXE 交给管理员运行。
    const QFileInfo bundled(QCoreApplication::applicationDirPath() + "/capture/PresentMon-2.5.1-x64.exe");
    captureElevationAllowed = allowCaptureElevation && targetProcessId && bundled.exists()
        && executable.canonicalFilePath() == bundled.canonicalFilePath();
    stopTimer.setInterval(3000);
    stopTimer.stop();
    captureSessionName = QStringLiteral("QtBenchmark-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    // 参数分别传递，带空格的路径/进程名无需拼接 shell 命令。
    // 独立会话名避免停止或覆盖用户已有的 ETW 采集会话。
    QStringList arguments{
        targetProcessId ? QStringLiteral("--process_id") : QStringLiteral("--process_name"),
        targetProcessId ? QString::number(targetProcessId) : targetProcessName.trimmed(),
        QStringLiteral("--output_stdout"), QStringLiteral("--no_console_stats"),
        QStringLiteral("--track_frame_type"), QStringLiteral("--write_display_time"), QStringLiteral("--terminate_on_proc_exit"),
        QStringLiteral("--session_name"),
        captureSessionName
    };
    if (targetProcessId && executable.canonicalFilePath() == bundled.canonicalFilePath())
        arguments.append(QStringLiteral("--track_pc_latency"));
    presentMonProcess.start(executable.absoluteFilePath(), arguments);
}

void PresentMonFrameSource::stopCapture()
{
    if (!captureActive || stopRequested) return;
    stopRequested = true;
    if (usingCaptureHost) {
        presentMonProcess.write("STOP\n");
        stopTimer.start(6000);
        return;
    }
    // 控制程序只结束本次随机命名的会话，原采集程序可刷出剩余帧并退出。
    // 不使用无会话名的全局停止，也不停止用户其他 PresentMon 实例。
    stopProcess.setStandardOutputFile(QProcess::nullDevice());
    stopProcess.setStandardErrorFile(QProcess::nullDevice());
    stopProcess.start(presentMonProcess.program(), {
        QStringLiteral("--session_name"), captureSessionName,
        QStringLiteral("--terminate_existing_session")});
    // 控制命令不可用时仍有超时兜底；这种情况不能保证 ETW 已清理。
    stopTimer.start();
}

void PresentMonFrameSource::readDiagnosticOutput()
{
    // 仅保留最后 8 KiB 的错误信息，stderr 绝不作为 CSV 解析。
    diagnosticOutput += presentMonProcess.readAllStandardError();
    if (usingCaptureHost && diagnosticOutput.contains("FRAME_LAB_CAPTURE_READY\n")) {
        diagnosticOutput.replace("FRAME_LAB_CAPTURE_READY\n", "");
        emit captureAuthorizationChanged(false);
    }
    diagnosticOutput = diagnosticOutput.right(8192);
}

void PresentMonFrameSource::readAvailableOutput()
{
    // 每个事件只处理有限的数据和行数，给界面输入、绘制留出执行机会。
    if (outputRejected) {
        presentMonProcess.readAllStandardOutput();
        if (processEnded) finishCapture();
        return;
    }
    pendingOutput += presentMonProcess.read(64 * 1024);
    qsizetype newline = -1;
    int processedLines = 0;
    while (processedLines < 256
           && (newline = pendingOutput.indexOf('\n', outputOffset)) >= 0) {
        // 超长行通常意味着输出格式不正确，防止无限积累内存。
        if (newline - outputOffset > 1024 * 1024) {
            outputRejected = true;
            pendingOutput.clear();
            outputOffset = 0;
            reportError(QStringLiteral("PresentMon 输出行超过 1 MiB，已停止采集。"));
            stopCapture();
            break;
        }
        QByteArray line = pendingOutput.mid(outputOffset, newline - outputOffset);
        outputOffset = newline + 1;
        ++processedLines;
        if (line.endsWith('\r')) line.chop(1);
        // 完整行才解码，避免 UTF-8 字符跨两次读取被截断。
        processCsvLine(QString::fromUtf8(line));
        if (outputRejected) { pendingOutput.clear(); outputOffset = 0; break; }
    }
    // 一批结束后才压缩一次；保留半行用于下一次读取。
    if (outputOffset > 0) {
        pendingOutput.remove(0, outputOffset);
        outputOffset = 0;
    }
    if (pendingOutput.size() > 8 * 1024 * 1024
        || (pendingOutput.indexOf('\n') < 0 && pendingOutput.size() > 1024 * 1024)) {
        outputRejected = true;
        pendingOutput.clear();
        reportError(QStringLiteral("PresentMon 输出行超过 1 MiB，已停止采集。"));
        stopCapture();
    }
    if (presentMonProcess.bytesAvailable() > 0 || pendingOutput.contains('\n')) {
        if (!outputDrainScheduled) {
            outputDrainScheduled = true;
            QTimer::singleShot(0, this, [this] {
                outputDrainScheduled = false;
                readAvailableOutput();
            });
        }
        return;
    }
    if (processEnded) {
        if (!outputRejected && !pendingOutput.isEmpty()) {
            const QByteArray tail = pendingOutput;
            pendingOutput.clear();
            processCsvLine(QString::fromUtf8(tail));
        }
        if (selectedChain.isEmpty() && !warmupRows.isEmpty()) {
            freezeStream();
            if (pendingOutput.contains('\n')) { readAvailableOutput(); return; }
        }
        if (!stopRequested) {
            if (processExitStatus != QProcess::NormalExit || processExitCode != 0)
                reportError(QStringLiteral("PresentMon 退出，代码 %1：%2")
                    .arg(processExitCode).arg(QString::fromUtf8(diagnosticOutput).trimmed()));
            else if (waitingForHeader)
                reportError(QStringLiteral("PresentMon 未输出有效的 CSV 标题。"));
        }
        finishCapture();
    }
}

void PresentMonFrameSource::reportError(const QString& message)
{
    if (errorReported) return;
    errorReported = true;
    emit captureError(message);
}

void PresentMonFrameSource::finishCapture()
{
    if (!captureActive || !processEnded || stopProcess.state() != QProcess::NotRunning
        || outputDrainScheduled || (!outputRejected && !pendingOutput.isEmpty())) return;
    stopTimer.stop();
    clearStreamWarmup();
    lastAcceptedFrame.invalidate();
    pendingOutput.clear();
    captureActive = false;
    emit captureStopped();
}

void PresentMonFrameSource::handleProcessError(QProcess::ProcessError error)
{
    if (!captureActive) return;
    if (!stopRequested) {
        reportError(QStringLiteral("PresentMon 进程错误：%1")
                    .arg(presentMonProcess.errorString()));
    }
    // FailedToStart 不保证触发 finished，所以在这里完成状态收尾。
    if (error == QProcess::FailedToStart) {processEnded=true;finishCapture();}
    else if (error != QProcess::Crashed) stopCapture();
}

void PresentMonFrameSource::handleProcessFinished(
    int exitCode, QProcess::ExitStatus exitStatus)
{
    processEnded = true;
    processExitCode = exitCode;
    processExitStatus = exitStatus;
    readDiagnosticOutput();
    if (!stopRequested && captureElevationAllowed && !usingCaptureHost
        && diagnosticOutput.toLower().contains("requires elevated privilege")
        && presentMonProcess.bytesAvailable() == 0 && pendingOutput.isEmpty() && waitingForHeader) {
        const QString host = QCoreApplication::applicationDirPath() + "/FrameLabCaptureHost.exe";
        if (QFileInfo::exists(host)) {
            usingCaptureHost = true;
            processEnded = false;
            diagnosticOutput.clear();
            emit captureAuthorizationChanged(true);
            presentMonProcess.start(host, {"--process-id", QString::number(captureTargetPid),
                "--session", captureSessionName});
            return;
        }
    }
    // 最后一行可能没有换行符，进程退出后也要解析。
    readAvailableOutput();
}

/*
 * 查询外部进程是否已经启动或正在启动。
 *
 * Starting 也算采集流程已开始，
 * 避免启动尚未完成时再次请求启动。
 */

bool PresentMonFrameSource::isCapturing() const{
    return presentMonProcess.state()
           !=QProcess::NotRunning;
}

bool PresentMonFrameSource::hasRecentFrame() const
{
    return captureActive && !stopRequested && lastAcceptedFrame.isValid()
        && lastAcceptedFrame.elapsed() < FrameStallMs;
}

/*
 * 处理已经整理好的一整行 CSV。
 */
void PresentMonFrameSource::processCsvLine(
    const QString& csvLine){
    /*
     * 忽略空行，不改变当前解析状态。
     */
    if(csvLine.trimmed().isEmpty() || processReflexLine(csvLine)){
        return;
    }

    /*
     * 新一次采集首先需要读取标题，
     * 让解析器找到帧时间所在的列。
     */
    if(waitingForHeader){
        const bool headerAccepted =
            csvParser.setHeader(csvLine);

        if(headerAccepted){
            waitingForHeader = false;
        }
        else{
            outputRejected = true;
            reportError(
                QStringLiteral(
                    "无法识别 CSV 标题：缺少有效的 MsBetweenPresents 或进程列，请使用随附的采集组件。\n收到：%1")
                    .arg(csvLine.left(240)));
            stopCapture();
        }
        // 标题不是数据，处理完直接返回。
        return;








    }
    // 字段校验由解析器负责；无效帧不发送，也不占用帧序号。
    PresentMonCsvParser::Row sample;
    if (!csvParser.inspectRow(csvLine, sample)) return;
    const bool hasIdentity = csvParser.hasSwapChainIdentity();
    if (!hasIdentity || !selectedChain.isEmpty()) {
        FrameData frame;
        DisplayedFrame displayed;
        if (csvParser.acceptRow(sample, frame, displayed)) {
            if (frame.frameTimeMs > 0) {
                if (streamWarmup.isActive()) clearStreamWarmup();
                lastAcceptedFrame.start();
                if (!reflexTiming) emit frameReceived(frame);
            }
            if (displayed.timeMs >= 0) emit displayedFrameReceived(displayed);
            return;
        }
        // 只有原链停帧，同时同一游戏继续输出其他交换链时才尝试重选。
        if (!hasIdentity || hasRecentFrame() || stopRequested || processEnded) return;
    }
    const quint32 pid = sample.pid;
    const QString& chain = sample.chain;
    if (sample.frameTimeMs <= 0 && !chainCandidates.contains(chain)) return;
    if (!warmupPid) warmupPid = pid;
    if (pid != warmupPid || chain == selectedChain) return;
    if (!chainCandidates.contains(chain) && chainCandidates.size() >= 16) {
        clearStreamWarmup();
        if (!selectedChain.isEmpty()) return;
        outputRejected = true;
        reportError("游戏呈现流过多，无法安全选择画面；已停止采集。");
        stopCapture();
        return;
    }
    auto& candidate = chainCandidates[chain];
    if (sample.frameTimeMs > 0 && (sample.presentTimeMs < 0 || sample.presentTimeMs > candidate.lastPresentMs)) {
        ++candidate.count;
        if (sample.presentTimeMs >= 0) candidate.lastPresentMs = sample.presentTimeMs;
        if (lastAcceptedFrame.isValid()) candidate.lastSeenMs = lastAcceptedFrame.elapsed();
    }
    warmupRows.append(csvLine);
    warmupBytes += csvLine.size() * 2;
    if (!streamWarmup.isActive()) streamWarmup.start();
    if (warmupRows.size() >= 2048 || warmupBytes >= 2 * 1024 * 1024) freezeStream();
































}

bool PresentMonFrameSource::processReflexLine(const QString& line)
{
    if (line == QStringLiteral("#FrameLabReflexLost")) {
        pendingReflexFrames.clear();
        lastReflexTime = -1.0;
        if (reflexTiming && !stopRequested) emit streamReplaced();
        return true;
    }
    if (!line.startsWith(QStringLiteral("#FrameLabReflex,"))) return false;
    if (!captureTargetPid || stopRequested) return true;

    const auto fields = line.split(QLatin1Char(','));
    if (fields.size() != 4) return true;
    bool idValid = false;
    bool timeValid = false;
    const auto pid = fields[1].toUInt();
    const auto id = fields[2].toULongLong(&idValid);
    const auto time = fields[3].toDouble(&timeValid);
    if (pid != captureTargetPid || !idValid || !timeValid || !std::isfinite(time)
        || time < 0.0 || time <= lastReflexTime) return true;

    if (lastReflexTime >= 0.0) {
        if (id == lastReflexId) return true;
        const auto duration = time - lastReflexTime;
        if (id < lastReflexId || (duration > FrameStallMs && id - lastReflexId > 1)) {
            // 标记断流时重建基准，避免把上一段与恢复后的第一帧连起来。
            if (id < lastReflexId && duration < CandidateSilenceMs) return true;
            pendingReflexFrames.clear();
            if (reflexTiming) emit streamReplaced();
        } else if (pendingReflexFrames.size() < 4096) {
            pendingReflexFrames.append(FrameData{reflexFrameIndex++, duration, time});
        }
    }
    lastReflexId = id;
    lastReflexTime = time;
    if (!selectedChain.isEmpty() && !waitingForHeader) publishReflexFrames();
    return true;
}

void PresentMonFrameSource::publishReflexFrames()
{
    if (stopRequested || pendingReflexFrames.isEmpty()) return;
    if (!reflexTiming) {
        if (pendingReflexFrames.size() < 2) return;
        reflexTiming = true;
        if (lastAcceptedFrame.isValid()) emit streamReplaced();
        streamDescription += QStringLiteral(" · 原始帧时间来自 NVIDIA Reflex");
        emit streamSelected(streamDescription);
    }
    QVector<FrameData> frames;
    frames.swap(pendingReflexFrames);
    for (const auto& frame : frames) emit frameReceived(frame);
}

void PresentMonFrameSource::clearStreamWarmup()
{
    streamWarmup.stop();
    chainCandidates.clear();
    warmupRows.clear();
    warmupBytes = 0;
}

void PresentMonFrameSource::freezeStream()
{
    if (warmupRows.isEmpty() || outputRejected) return;
    const bool replacing = !selectedChain.isEmpty();
    QString best;
    ChainCandidate first;
    int second = 0;
    for (auto it = chainCandidates.cbegin(); it != chainCandidates.cend(); ++it) {
        if (it->count > first.count) {
            second = first.count;
            first = it.value();
            best = it.key();
        } else {
            second = qMax(second, it->count);
        }
    }
    const bool ambiguous = second > 0 && first.count < second * 1.25;
    // 旧链停帧后也只换到持续出帧且明显占优的候选，忽略短暂出现的辅助画面。
    if (replacing && (stopRequested || processEnded || ambiguous
                      || first.count < MinimumReplacementFrames
                      || lastAcceptedFrame.elapsed() - first.lastSeenMs > CandidateSilenceMs)) {
        clearStreamWarmup();
        return;
    }
    if (ambiguous) {
        outputRejected = true;
        clearStreamWarmup();
        reportError("检测到活跃度相近的多个游戏画面，无法确定主呈现流；请关闭辅助游戏窗口后重试。");
        stopCapture(); return;
    }
    const QString previousChain = selectedChain;
    csvParser.selectSwapChain(warmupPid, best);
    selectedChain = best;
    streamDescription = QString("PID %1 · 交换链 %2 · 预热%3条/%4链 · 按活跃度选择（非主画面证明）")
        .arg(warmupPid).arg(best).arg(warmupRows.size()).arg(chainCandidates.size());
    if (replacing) {
        clearStreamWarmup();
        pendingReflexFrames.clear();
        lastReflexTime = -1.0;
        qInfo().noquote() << "PresentMon swap chain changed:" << warmupPid << previousChain << best;
        emit streamReplaced();
        emit streamSelected(streamDescription);
        // 换链后的录制从下一条实时帧开始，不回填选择候选时缓存的旧时间段。
        return;
    }
    // 回放走原有256行事件预算；只回放选中的链，避免阻塞和混算。
    QByteArray replay;
    for (const auto& row : warmupRows) {
        PresentMonCsvParser::Row sample;
        if (csvParser.inspectRow(row, sample) && sample.chain == best)
            replay += row.toUtf8() + '\n';
    }
    clearStreamWarmup();
    emit streamSelected(streamDescription);
    publishReflexFrames();
    // 插入尚未消费的游标处，预热帧一定先于后续实时帧；不递归发信号。
    pendingOutput.insert(outputOffset, replay);
    if (!outputDrainScheduled) {
        outputDrainScheduled = true;
        QTimer::singleShot(0, this, [this] { outputDrainScheduled = false; readAvailableOutput(); });
    }
}
