#pragma once

#include <QObject>
#include <QVariantList>

#include "core/BenchmarkSession.h"

class QProcess;
class GameArtwork;

/* Qt Quick 主页的只读数据模型。
 * 正式窗口由 MainWindow 传入已有历史快照；独立原型才从 SQLite 只读加载。
 * 它不启动采集、写入测试或上传。
 */
class QuickHomeSnapshot : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList hardwareRows READ hardwareRows NOTIFY hardwareRowsChanged)
    Q_PROPERTY(QVariantList hardwareSections READ hardwareSections NOTIFY hardwareRowsChanged)
    Q_PROPERTY(QVariantList gameRows READ gameRows NOTIFY historyChanged)
    Q_PROPERTY(int testCount READ testCount NOTIFY historyChanged)
    Q_PROPERTY(int gameCount READ gameCount NOTIFY historyChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
public:
    explicit QuickHomeSnapshot(QObject* parent = nullptr, const QString& dataDirectory = QString());
    ~QuickHomeSnapshot() override;
    QVariantList hardwareRows() const { return hardware; }
    QVariantList hardwareSections() const;
    QVariantList gameRows() const { return games; }
    int testCount() const { return tests; }
    int gameCount() const { return distinctGames; }
    QString status() const { return statusText; }
    bool isHardwareProbeRunning() const;

    Q_INVOKABLE void refreshHistory();
    void startHardwareProbe();
    void setHardware(const QString& cpuName, const QString& gpuName);
    void setHistory(const std::vector<BenchmarkSession>& sessions);
    void setHistoryCounts(int testCount,int gameCount);
    QString hardwareDetails() const { return details; }

signals:
    void hardwareRowsChanged();
    void historyChanged();
    void statusChanged();

private:
    void setHardwareValue(int row, const QString& value);
    void setStatus(const QString& value);

    QVariantList hardware;
    QVariantList games;
    int tests = 0;
    int distinctGames = 0;
    QString statusText;
    QString dataRoot;
    QString details;
    bool extendedCpuReady = false;
    bool extendedGpuReady = false;
    QProcess* hardwareProbe = nullptr;
    GameArtwork* artwork = nullptr;
};
