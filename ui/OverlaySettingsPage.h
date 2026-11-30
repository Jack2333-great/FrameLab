#pragma once

#include "overlay/OverlayController.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QFontComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QKeySequenceEdit;
class QSpinBox;

/* 悬浮窗配置页：动态列出硬件传感器，并把所有修改立即交给控制器预览和持久化。 */
class OverlaySettingsPage : public QWidget
{
    Q_OBJECT
public:
    explicit OverlaySettingsPage(OverlayController* overlayController, QWidget* parent = nullptr);

private:
    OverlayController* controller = nullptr;
    OverlaySettings working;
    QVector<OverlayMetricDescriptor> descriptors;
    bool updating = false;
    QCheckBox* enabledCheck = nullptr;
    QPushButton* monitoringButton = nullptr;
    QWidget* settingsContainer = nullptr;
    QCheckBox* autoDetectCheck = nullptr;
    QCheckBox* perGameProfilesCheck = nullptr;
    QCheckBox* launchRtssCheck = nullptr;
    QCheckBox* foregroundCheck = nullptr;
    QCheckBox* unavailableCheck = nullptr;
    QCheckBox* previewCheck = nullptr;
    QCheckBox* editPositionCheck = nullptr;
    QLineEdit* processEdit = nullptr;
    QComboBox* runningWindowsCombo = nullptr;
    QLabel* targetStatus = nullptr;
    QLabel* sensorStatus = nullptr;
    QLabel* rtssStatus = nullptr;
    QLabel* profileStatus = nullptr;
    QComboBox* outputModeCombo = nullptr;
    QKeySequenceEdit* toggleShortcutEdit = nullptr;
    QKeySequenceEdit* editShortcutEdit = nullptr;
    QLineEdit* searchEdit = nullptr;
    QListWidget* metricList = nullptr;
    QLineEdit* aliasEdit = nullptr;
    QSpinBox* precisionSpin = nullptr;
    QPushButton* itemColorButton = nullptr;
    QComboBox* layoutCombo = nullptr;
    QComboBox* anchorCombo = nullptr;
    QSpinBox* columnsSpin = nullptr;
    QSpinBox* refreshSpin = nullptr;
    QFontComboBox* fontCombo = nullptr;
    QSpinBox* fontSizeSpin = nullptr;
    QSpinBox* scaleSpin = nullptr;
    QSpinBox* paddingSpin = nullptr;
    QSpinBox* spacingSpin = nullptr;
    QSpinBox* opacitySpin = nullptr;
    QSpinBox* offsetXSpin = nullptr;
    QSpinBox* offsetYSpin = nullptr;
    QCheckBox* boldCheck = nullptr;
    QCheckBox* outlineCheck = nullptr;
    QPushButton* backgroundColorButton = nullptr;
    QPushButton* textColorButton = nullptr;
    QPushButton* accentColorButton = nullptr;

    void loadSettings(const OverlaySettings& settings);
    void rebuildMetricList(const QVector<OverlayMetricDescriptor>& catalog);
    void applyControls();
    void applyMetricSelection();
    void loadCurrentMetricEditor();
    void applyCurrentMetricEditor();
    void scanWindows();
    void chooseColor(QPushButton* button, QColor& target);
    static void displayColor(QPushButton* button, const QColor& color);
};
