#pragma once

#include "OverlayTypes.h"

#include <QProcess>
#include <QTimer>

/*
 * HardwareSensorSource
 *
 * 管理只读 .NET 传感器辅助进程，并把每行 JSON 转换为 Qt 快照。
 * 辅助进程崩溃时有限频率重启；本类不负责选择或绘制指标。
 */
class HardwareSensorSource : public QObject
{
    Q_OBJECT
public:
    explicit HardwareSensorSource(QObject* parent = nullptr);
    ~HardwareSensorSource() override;
    void setProgramPath(const QString& path) { programPath = path; }
    QString program() const { return programPath; }
    void start(int intervalMs = 500);
    void stop();
    bool isRunning() const;
    static bool parseSnapshot(const QByteArray& json, HardwareSensorSnapshot& output, QString* error = nullptr);

signals:
    void snapshotReady(const HardwareSensorSnapshot& snapshot);
    void statusChanged(const QString& status, bool error);

private:
    QProcess process;
    QTimer restartTimer;
    // 启停超时由事件循环处理，切页不能同步等待辅助进程。
    QTimer stopDeadline;
    QTimer startDeadline;
    QByteArray pendingOutput;
    QByteArray diagnosticOutput;
    QString programPath;
    int requestedIntervalMs = 500;
    bool wanted = false;
    bool stopping = false;
    void launch();
    void readOutput();
    void readError();
};
