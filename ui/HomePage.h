#pragma once

#include <QWidget>
#include <vector>

#include "core/BenchmarkSession.h"

class QLabel;
class QPushButton;
class GameSpaceWidget;
class GameArtwork;

/* 主页只汇总本机信息与历史概况，不直接修改测试记录。 */
class HomePage : public QWidget
{
    Q_OBJECT
public:
    explicit HomePage(QWidget* parent = nullptr);
    ~HomePage() override;
    void setHardware(const QString& cpuName, const QString& gpuName);
    void setHistory(const std::vector<BenchmarkSession>& sessions);

signals:
    void startTestRequested();
    void refreshRequested();
    void browseHistoryRequested();

private:
    void paintEvent(QPaintEvent* event) override;
    void loadExtendedHardware();
    QLabel* cpuValue = nullptr;
    QLabel* gpuValue = nullptr;
    QLabel* motherboardValue = nullptr;
    QLabel* memoryValue = nullptr;
    QLabel* monitorValue = nullptr;
    QLabel* networkValue = nullptr;
    QLabel* storageValue = nullptr;
    QLabel* testCount = nullptr;
    QLabel* gameCount = nullptr;
    QLabel* recentGames = nullptr;
    GameSpaceWidget* gameSpace = nullptr;
    GameArtwork* artwork = nullptr;
    QString hardwareDetails;
    bool extendedCpuReady = false;
    bool extendedGpuReady = false;
};
