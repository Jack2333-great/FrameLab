#include "HardwareSensorSource.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>

HardwareSensorSource::HardwareSensorSource(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<HardwareSensorSnapshot>();
    programPath = QDir(QCoreApplication::applicationDirPath())
        .filePath("hardware/HardwareSensorBridge.exe");
    process.setProcessChannelMode(QProcess::SeparateChannels);
    stopDeadline.setSingleShot(true);
    stopDeadline.setInterval(1500);
    connect(&stopDeadline, &QTimer::timeout, this, [this] {
        if (stopping && isRunning()) process.kill();
    });
    startDeadline.setSingleShot(true);
    startDeadline.setInterval(1500);
    connect(&startDeadline, &QTimer::timeout, this, [this] {
        if (wanted && !stopping && process.state() == QProcess::Starting) {
            emit statusChanged("硬件监控组件启动超时。", true);
            process.kill();
        }
    });
    connect(&process, &QProcess::started, this, [this] {
        startDeadline.stop();
        // 用户可能在 Starting 状态就离开页面；Windows 此时才有可终止的进程。
        if (stopping || !wanted) process.terminate();
        else emit statusChanged("正在读取硬件传感器…", false);
    });
    connect(&process, &QProcess::readyReadStandardOutput, this, &HardwareSensorSource::readOutput);
    connect(&process, &QProcess::readyReadStandardError, this, &HardwareSensorSource::readError);
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        // 主动停止时 terminate/kill 也可能触发 Crashed，不能误报为采集故障。
        startDeadline.stop();
        if (error == QProcess::FailedToStart) {
            // 启动失败没有 finished 信号，必须解除停止状态以允许下一次重试。
            stopDeadline.stop(); stopping = false;
        }
        if (!wanted || stopping) return;
        emit statusChanged("硬件监控进程错误：" + process.errorString(), true);
        if (wanted && !restartTimer.isActive()) restartTimer.start();
    });
    connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        startDeadline.stop(); stopDeadline.stop();
        const bool intentional = stopping;
        stopping = false;
        pendingOutput.clear();
        if (intentional) {
            // 快速离开又返回时，只在旧进程真正退出后启动一个新实例。
            if (wanted) QTimer::singleShot(0, this, &HardwareSensorSource::launch);
            return;
        }
        if (wanted) {
            const QString detail = QString::fromUtf8(diagnosticOutput).trimmed().right(300);
            emit statusChanged(QString("硬件监控已停止（%1）%2").arg(code).arg(detail.isEmpty() ? "" : "：" + detail), true);
            if (!restartTimer.isActive()) restartTimer.start();
        }
    });
    restartTimer.setSingleShot(true);
    restartTimer.setInterval(3000);
    connect(&restartTimer, &QTimer::timeout, this, &HardwareSensorSource::launch);
}

HardwareSensorSource::~HardwareSensorSource()
{
    stop();
    // 仅销毁阶段同步回收，正常导航/设置更新绝不走阻塞等待。
    if (isRunning()) { process.kill(); process.waitForFinished(1000); }
}

void HardwareSensorSource::start(int intervalMs)
{
    requestedIntervalMs = qBound(200, intervalMs, 5000);
    wanted = true;
    if (!stopping && !isRunning()) launch();
}

void HardwareSensorSource::stop()
{
    wanted = false;
    restartTimer.stop();
    startDeadline.stop();
    if (isRunning() && !stopping) {
        stopping = true;
        process.terminate();
        stopDeadline.start();
    }
    pendingOutput.clear();
}

bool HardwareSensorSource::isRunning() const { return process.state() != QProcess::NotRunning; }

void HardwareSensorSource::launch()
{
    if (!wanted || stopping || isRunning()) return;
    if (!QFileInfo::exists(programPath)) {
        emit statusChanged("找不到硬件监控组件：" + QDir::toNativeSeparators(programPath), true);
        return;
    }
    pendingOutput.clear(); diagnosticOutput.clear();
    process.start(programPath, {QString("--interval-ms=%1").arg(requestedIntervalMs)});
    startDeadline.start();
}

void HardwareSensorSource::readOutput()
{
    const QByteArray incoming = process.readAllStandardOutput();
    if (!wanted || stopping) return;
    pendingOutput += incoming;
    qsizetype newline = -1;
    while ((newline = pendingOutput.indexOf('\n')) >= 0) {
        QByteArray line = pendingOutput.left(newline).trimmed();
        pendingOutput.remove(0, newline + 1);
        if (line.isEmpty()) continue;
        if (line.size() > 4 * 1024 * 1024) {
            emit statusChanged("硬件传感器快照超过 4 MiB，已忽略。", true);
            continue;
        }
        HardwareSensorSnapshot snapshot;
        QString error;
        if (parseSnapshot(line, snapshot, &error)) {
            emit snapshotReady(snapshot);
            emit statusChanged(QString("已发现 %1 项硬件传感器").arg(snapshot.sensors.size()), false);
        } else emit statusChanged(error, true);
    }
    if (pendingOutput.size() > 4 * 1024 * 1024) pendingOutput.clear();
}

void HardwareSensorSource::readError()
{
    diagnosticOutput += process.readAllStandardError();
    diagnosticOutput = diagnosticOutput.right(8192);
}

bool HardwareSensorSource::parseSnapshot(const QByteArray& json, HardwareSensorSnapshot& output, QString* error)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (!document.isObject() || document.object().value("type").toString() != "snapshot") {
        if (error) *error = "硬件传感器 JSON 无效：" + parseError.errorString();
        return false;
    }
    HardwareSensorSnapshot parsed;
    const QJsonObject root = document.object();
    parsed.timestampUtc = QDateTime::fromString(root.value("timestampUtc").toString(), Qt::ISODateWithMs);
    if (!parsed.timestampUtc.isValid()) parsed.timestampUtc = QDateTime::currentDateTimeUtc();
    const QJsonArray sensors = root.value("sensors").toArray();
    parsed.sensors.reserve(sensors.size());
    for (const QJsonValue& entry : sensors) {
        if (!entry.isObject()) continue;
        const QJsonObject object = entry.toObject();
        HardwareSensorValue sensor;
        sensor.id = object.value("id").toString().trimmed();
        sensor.hardwareId = object.value("hardwareId").toString();
        sensor.hardwareName = object.value("hardwareName").toString();
        sensor.hardwareType = object.value("hardwareType").toString();
        sensor.name = object.value("name").toString();
        sensor.sensorType = object.value("sensorType").toString();
        sensor.unit = object.value("unit").toString();
        sensor.available = object.value("value").isDouble();
        sensor.value = object.value("value").toDouble();
        sensor.minimum = object.value("min").toDouble();
        sensor.maximum = object.value("max").toDouble();
        if (sensor.id.isEmpty() || sensor.name.isEmpty()
            || (sensor.available && !std::isfinite(sensor.value))) continue;
        parsed.sensors.append(sensor);
    }
    output = parsed;
    return true;
}
