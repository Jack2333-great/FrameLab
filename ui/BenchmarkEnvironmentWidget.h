#pragma once
#include <QWidget>
#include <QMap>
#include <QVariantMap>
#include <QStringList>
#include "core/BenchmarkSession.h"

class QLineEdit;
class QComboBox;
class QLabel;
class QPushButton;
class QFileSystemWatcher;
class QTimer;

/*
 * 测试环境编辑器：只管理配置输入，不采集帧、不计算指标。
 * snapshot() 返回配置副本，记录开始后修改编辑器不影响本次 Session。
 */
class BenchmarkEnvironmentWidget : public QWidget
{
    Q_OBJECT
public:
    explicit BenchmarkEnvironmentWidget(QWidget* parent = nullptr, const QString& catalogPath = QString());
    // 标准化空字段并保存当前时间，返回不包含帧和结果的独立副本。
    BenchmarkSession snapshot() const;
    // 加载历史记录时恢复字段；不重新识别硬件覆盖历史值。
    void setSession(const BenchmarkSession& session);
    // 开始新一轮测试：保留本机可用的 GPU 选择，重新检测硬件，不继承旧报告的设备字符串。
    void setNewTestEnvironment(const BenchmarkSession& session);
    QString summary() const;
    // 选择目标时异步识别；只填未知或本类上次自动填写的值，不覆盖手动修正。
    void detectGameConfiguration(const QString& executable);
    bool isConfigurationPending() const { return configurationPending; }
    QVariantMap configurationSnapshot() const;
    // 内部维护/测试入口；玩家界面不提供规则文件导入操作。
    bool importGameRules(const QString& path, QString& error);
signals:
    void configurationDetected();
    void configurationStateChanged();
private:
    QLineEdit *game, *resolution, *preset, *rtPreset, *upscaling, *quality, *cpu;
    QComboBox *rayTracing, *gpu;
    QLabel* hardwareStatus;
    QLabel* configurationStatus;
    QString selectedExecutable;
    QString rulesFile;
    QMap<QString, QString> automaticValues;
    quint64 configurationRequest = 0;
    bool configurationPending = false;
    int automaticRayTracing = -1;
    QMap<QString,QString> savedGameSettings;
    QStringList configurationNotes;
    QPushButton* readConfigurationButton = nullptr;
    QFileSystemWatcher* configurationWatcher = nullptr;
    QTimer* configurationDebounce = nullptr;
    // 读取本机硬件名称，GPU 仅选一个真实适配器；重新识别保留仍可用的手动选择。
    void detectHardware();
};
