#include "OverlaySettingsPage.h"

#include <QAbstractItemModel>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include "WindowIcon.h"
#include <QFontComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>
#include "ui/CardShadow.h"

namespace {
QFrame* card(QWidget* parent, const QString& title)
{
    auto* frame = new QFrame(parent);
    frame->setProperty("dashboardCard", true);
    installCardShadow(frame);
    auto* layout = new QVBoxLayout(frame);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);
    auto* label = new QLabel(title, frame);
    label->setProperty("sectionTitle", true);
    layout->addWidget(label);
    return frame;
}

QSpinBox* spin(int minimum, int maximum, const QString& suffix, QWidget* parent)
{
    auto* value = new QSpinBox(parent);
    value->setRange(minimum, maximum);
    value->setSuffix(suffix);
    return value;
}
}

OverlaySettingsPage::OverlaySettingsPage(OverlayController* overlayController, QWidget* parent)
    : QWidget(parent), controller(overlayController), working(overlayController->settings())
{
    setObjectName("overlaySettingsPage");
    auto* pageLayout = new QVBoxLayout(this);
    pageLayout->setContentsMargins(34, 30, 34, 24);
    pageLayout->setSpacing(12);
    auto* title = new QLabel("游戏监测", this);
    title->setProperty("pageTitle", true);
    pageLayout->addWidget(title);
    auto* subtitle = new QLabel("附着到游戏窗口，按实际传感器自由组合帧率、逐核心 CPU、GPU、显存和内存信息。", this);
    subtitle->setProperty("pageSubtitle", true);
    subtitle->setWordWrap(true);
    pageLayout->addWidget(subtitle);
    monitoringButton = new QPushButton("关闭游戏监测", this);
    monitoringButton->setCheckable(true);
    monitoringButton->setObjectName("residentMonitoringButton");
    pageLayout->addWidget(monitoringButton);
    auto* outputStatus = new QLabel(controller->outputStatusText(), this);
    outputStatus->setObjectName("overlayOutputStatus"); outputStatus->setWordWrap(true);
    pageLayout->addWidget(outputStatus);
    auto* restoreOutput = new QPushButton("打开 RTSS 总显示开关", this);
    restoreOutput->setObjectName("overlayRestoreOutputButton"); restoreOutput->hide();
    restoreOutput->setToolTip("恢复全部 RTSS 悬浮信息，不修改游戏、安全设置或限帧。");
    pageLayout->addWidget(restoreOutput);
    connect(restoreOutput, &QPushButton::clicked, controller, &OverlayController::restoreRtssDisplay);
    connect(controller, &OverlayController::outputStatusChanged, this,
        [outputStatus, restoreOutput](const QString& status, bool error, bool canRestore) {
            outputStatus->setText(status); outputStatus->setProperty("error", error);
            restoreOutput->setVisible(canRestore);
        });

    auto* scroll = new QScrollArea(this);
    settingsContainer = scroll;
    scroll->setObjectName("overlaySettingsScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* content = new QWidget(scroll);
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 8, 0, 8);
    contentLayout->setSpacing(14);

    QFrame* targetCard = card(content, "目标游戏与显示状态");
    auto* targetLayout = qobject_cast<QVBoxLayout*>(targetCard->layout());
    auto* enableRow = new QGridLayout;
    enabledCheck = new QCheckBox("常驻游戏监测", targetCard);
    enabledCheck->setObjectName("overlayEnabledCheck");
    foregroundCheck = new QCheckBox("仅在目标游戏位于前台时显示", targetCard);
    unavailableCheck = new QCheckBox("显示暂不可用的项目", targetCard);
    previewCheck = new QCheckBox("在主窗口预览", targetCard);
    editPositionCheck = new QCheckBox("拖动调整位置", targetCard);
    // 保留原业务对象名供 Quick 适配，用户入口是页面顶部独立按钮。
    enabledCheck->hide();
    enableRow->addWidget(foregroundCheck, 0, 1);
    enableRow->addWidget(unavailableCheck, 0, 2);
    enableRow->addWidget(previewCheck, 1, 0);
    enableRow->addWidget(editPositionCheck, 1, 1);
    enableRow->setColumnStretch(2, 1);
    targetLayout->addLayout(enableRow);
    auto* targetRow = new QGridLayout;
    processEdit = new QLineEdit(targetCard);
    processEdit->setObjectName("overlayTargetProcessEdit");
    processEdit->setPlaceholderText("游戏进程名，例如 game.exe");
    runningWindowsCombo = new QComboBox(targetCard);
    runningWindowsCombo->setObjectName("overlayRunningWindowsCombo");
    auto* scan = new QPushButton("扫描可见窗口", targetCard);
    scan->setObjectName("overlayScanWindowsButton");
    targetRow->addWidget(new QLabel("目标进程", targetCard), 0, 0);
    targetRow->addWidget(processEdit, 0, 1, 1, 3);
    targetRow->addWidget(new QLabel("可见窗口", targetCard), 1, 0);
    targetRow->addWidget(runningWindowsCombo, 1, 1, 1, 2);
    targetRow->addWidget(scan, 1, 3);
    targetRow->setColumnStretch(1, 1);
    targetLayout->addLayout(targetRow);
    targetStatus = new QLabel("尚未找到目标窗口。", targetCard);
    targetStatus->setObjectName("overlayTargetStatus");
    sensorStatus = new QLabel("正在启动硬件传感器…", targetCard);
    sensorStatus->setObjectName("overlaySensorStatus");
    targetLayout->addWidget(targetStatus);
    targetLayout->addWidget(sensorStatus);
    contentLayout->addWidget(targetCard);

    QFrame* compatibilityCard = card(content, "全屏兼容与快捷键");
    auto* compatibilityLayout = qobject_cast<QVBoxLayout*>(compatibilityCard->layout());
    auto* compatibilityForm = new QFormLayout;
    compatibilityForm->setHorizontalSpacing(16); compatibilityForm->setVerticalSpacing(9);
    autoDetectCheck = new QCheckBox("由 RTSS 3D 活动与前台窗口自动识别游戏", compatibilityCard);
    perGameProfilesCheck = new QCheckBox("按游戏保存独立显示项目、样式与位置", compatibilityCard);
    outputModeCombo = new QComboBox(compatibilityCard);
    outputModeCombo->setObjectName("overlayOutputModeCombo");
    outputModeCombo->addItems({"自动 · 优先 RTSS（推荐）", "自绘悬浮窗 · 桌面兼容", "RTSS 游戏内显示 · 全屏兼容"});
    launchRtssCheck = new QCheckBox("监测开启时自动启动 RTSS", compatibilityCard);
    toggleShortcutEdit = new QKeySequenceEdit(compatibilityCard);
    toggleShortcutEdit->setObjectName("overlayToggleShortcutEdit");
    toggleShortcutEdit->setMaximumSequenceLength(1);
    editShortcutEdit = new QKeySequenceEdit(compatibilityCard);
    editShortcutEdit->setObjectName("overlayEditShortcutEdit");
    editShortcutEdit->setMaximumSequenceLength(1);
    auto* rtssRow = new QWidget(compatibilityCard);
    auto* rtssRowLayout = new QHBoxLayout(rtssRow);
    rtssRowLayout->setContentsMargins(0, 0, 0, 0);
    auto* launchRtssButton = new QPushButton("启动 RTSS", rtssRow);
    launchRtssButton->setObjectName("overlayLaunchRtssButton");
    auto* removeProfileButton = new QPushButton("删除当前游戏独立配置", rtssRow);
    removeProfileButton->setObjectName("overlayRemoveProfileButton");
    rtssRowLayout->addWidget(launchRtssCheck); rtssRowLayout->addStretch();
    rtssRowLayout->addWidget(launchRtssButton); rtssRowLayout->addWidget(removeProfileButton);
    compatibilityForm->addRow("游戏识别", autoDetectCheck);
    compatibilityForm->addRow("配置作用域", perGameProfilesCheck);
    compatibilityForm->addRow("输出通道", outputModeCombo);
    compatibilityForm->addRow("RTSS", rtssRow);
    compatibilityForm->addRow("显示 / 隐藏", toggleShortcutEdit);
    compatibilityForm->addRow("位置编辑", editShortcutEdit);
    compatibilityLayout->addLayout(compatibilityForm);
    rtssStatus = new QLabel(controller->rtssStatusText(), compatibilityCard);
    rtssStatus->setObjectName("overlayRtssStatus");
    rtssStatus->setWordWrap(true);
    profileStatus = new QLabel("当前使用全局悬浮配置。", compatibilityCard);
    profileStatus->setObjectName("overlayProfileStatus");
    compatibilityLayout->addWidget(rtssStatus);
    compatibilityLayout->addWidget(profileStatus);

    QFrame* metricsCard = card(content, "显示项目 · 勾选、排序与命名");
    auto* metricsLayout = qobject_cast<QVBoxLayout*>(metricsCard->layout());
    searchEdit = new QLineEdit(metricsCard);
    searchEdit->setObjectName("overlayMetricSearchEdit");
    searchEdit->setPlaceholderText("搜索 CPU Core、Temperature、GPU Memory、Power 等传感器");
    metricsLayout->addWidget(searchEdit);
    metricList = new QListWidget(metricsCard);
    metricList->setObjectName("overlayMetricList");
    metricList->setMinimumHeight(310);
    metricList->setDragDropMode(QAbstractItemView::InternalMove);
    metricList->setDefaultDropAction(Qt::MoveAction);
    metricList->setAlternatingRowColors(true);
    metricsLayout->addWidget(metricList);
    auto* metricEditor = new QHBoxLayout;
    aliasEdit = new QLineEdit(metricsCard);
    aliasEdit->setObjectName("overlayMetricAliasEdit");
    aliasEdit->setPlaceholderText("自定义显示名称");
    precisionSpin = spin(0, 3, " 位小数", metricsCard);
    precisionSpin->setObjectName("overlayMetricPrecisionSpin");
    itemColorButton = new QPushButton("项目颜色", metricsCard);
    itemColorButton->setObjectName("overlayMetricColorButton");
    metricEditor->addWidget(new QLabel("当前项目", metricsCard));
    metricEditor->addWidget(aliasEdit, 1);
    metricEditor->addWidget(precisionSpin);
    metricEditor->addWidget(itemColorButton);
    metricsLayout->addLayout(metricEditor);
    // 指标和外观并列：一边选择内容，一边实时调整样式，避免沿长页面反复滚动。
    auto* editorColumns = new QHBoxLayout;
    editorColumns->setSpacing(14);
    editorColumns->addWidget(metricsCard, 5);

    QFrame* styleCard = card(content, "排列与外观");
    auto* styleLayout = qobject_cast<QVBoxLayout*>(styleCard->layout());
    auto* form = new QFormLayout;
    form->setHorizontalSpacing(16); form->setVerticalSpacing(9);
    layoutCombo = new QComboBox(styleCard);
    layoutCombo->addItems({"纵向", "横向", "网格"});
    layoutCombo->setObjectName("overlayLayoutCombo");
    columnsSpin = spin(1, 12, " 列", styleCard);
    anchorCombo = new QComboBox(styleCard);
    anchorCombo->addItems({"左上", "上中", "右上", "左中", "中央", "右中", "左下", "下中", "右下"});
    offsetXSpin = spin(-2000, 2000, " px", styleCard);
    offsetYSpin = spin(-2000, 2000, " px", styleCard);
    refreshSpin = spin(200, 5000, " ms", styleCard); refreshSpin->setSingleStep(100);
    fontCombo = new QFontComboBox(styleCard);
    fontSizeSpin = spin(8, 48, " px", styleCard);
    scaleSpin = spin(50, 250, "%", styleCard); scaleSpin->setSingleStep(5);
    paddingSpin = spin(0, 48, " px", styleCard);
    spacingSpin = spin(0, 36, " px", styleCard);
    opacitySpin = spin(0, 100, "%", styleCard);
    boldCheck = new QCheckBox("粗体", styleCard);
    outlineCheck = new QCheckBox("文字描边", styleCard);
    auto* layoutRow = new QWidget(styleCard); auto* layoutRowLayout = new QHBoxLayout(layoutRow);
    layoutRowLayout->setContentsMargins(0,0,0,0); layoutRowLayout->addWidget(layoutCombo); layoutRowLayout->addWidget(columnsSpin);
    auto* offsetRow = new QWidget(styleCard); auto* offsetLayout = new QHBoxLayout(offsetRow);
    offsetLayout->setContentsMargins(0,0,0,0); offsetLayout->addWidget(offsetXSpin); offsetLayout->addWidget(offsetYSpin);
    auto* fontRow = new QWidget(styleCard); auto* fontLayout = new QHBoxLayout(fontRow);
    fontLayout->setContentsMargins(0,0,0,0); fontLayout->addWidget(fontCombo,1); fontLayout->addWidget(fontSizeSpin); fontLayout->addWidget(boldCheck);
    auto* sizeRow = new QWidget(styleCard); auto* sizeLayout = new QHBoxLayout(sizeRow);
    sizeLayout->setContentsMargins(0,0,0,0); sizeLayout->addWidget(scaleSpin); sizeLayout->addWidget(paddingSpin); sizeLayout->addWidget(spacingSpin);
    auto* colors = new QWidget(styleCard); auto* colorLayout = new QHBoxLayout(colors);
    colorLayout->setContentsMargins(0,0,0,0);
    backgroundColorButton = new QPushButton("背景", colors);
    textColorButton = new QPushButton("数值", colors);
    accentColorButton = new QPushButton("标签", colors);
    colorLayout->addWidget(backgroundColorButton); colorLayout->addWidget(textColorButton);
    colorLayout->addWidget(accentColorButton); colorLayout->addWidget(opacitySpin); colorLayout->addWidget(outlineCheck);
    form->addRow("排列方式", layoutRow);
    form->addRow("附着位置", anchorCombo);
    form->addRow("位置偏移", offsetRow);
    form->addRow("刷新间隔", refreshSpin);
    form->addRow("字体", fontRow);
    form->addRow("尺寸", sizeRow);
    form->addRow("颜色与效果", colors);
    styleLayout->addLayout(form);
    editorColumns->addWidget(styleCard, 5);
    contentLayout->addLayout(editorColumns);
    contentLayout->addWidget(compatibilityCard);
    contentLayout->addStretch();
    scroll->setWidget(content);
    pageLayout->addWidget(scroll, 1);

    // 稳定控件名是 Quick 适配器的接口；业务信号和原配置结构保持不变。
    foregroundCheck->setObjectName("overlayForegroundCheck");
    unavailableCheck->setObjectName("overlayUnavailableCheck");
    previewCheck->setObjectName("overlayPreviewCheck");
    editPositionCheck->setObjectName("overlayEditPositionCheck");
    autoDetectCheck->setObjectName("overlayAutoDetectCheck");
    perGameProfilesCheck->setObjectName("overlayPerGameProfilesCheck");
    launchRtssCheck->setObjectName("overlayLaunchRtssCheck");
    columnsSpin->setObjectName("overlayColumnsSpin");
    anchorCombo->setObjectName("overlayAnchorCombo");
    offsetXSpin->setObjectName("overlayOffsetXSpin");
    offsetYSpin->setObjectName("overlayOffsetYSpin");
    refreshSpin->setObjectName("overlayRefreshSpin");
    fontCombo->setObjectName("overlayFontCombo");
    fontSizeSpin->setObjectName("overlayFontSizeSpin");
    scaleSpin->setObjectName("overlayScaleSpin");
    paddingSpin->setObjectName("overlayPaddingSpin");
    spacingSpin->setObjectName("overlaySpacingSpin");
    opacitySpin->setObjectName("overlayOpacitySpin");
    boldCheck->setObjectName("overlayBoldCheck");
    outlineCheck->setObjectName("overlayOutlineCheck");
    backgroundColorButton->setObjectName("overlayBackgroundColorButton");
    textColorButton->setObjectName("overlayTextColorButton");
    accentColorButton->setObjectName("overlayAccentColorButton");
    connect(scan, &QPushButton::clicked, this, &OverlaySettingsPage::scanWindows);
    connect(runningWindowsCombo, &QComboBox::activated, this, [this](int index) {
        const QString process = runningWindowsCombo->itemData(index).toString();
        if (!process.isEmpty()) {
            // 用户明确选择优先于自动识别，不能选择了CS2却继续监测其它进程。
            updating = true;
            autoDetectCheck->setChecked(false);
            processEdit->setText(process);
            updating = false;
            applyControls();
        }
    });
    connect(processEdit, &QLineEdit::editingFinished, this, &OverlaySettingsPage::applyControls);
    connect(enabledCheck, &QCheckBox::toggled, this, &OverlaySettingsPage::applyControls);
    connect(monitoringButton, &QPushButton::clicked, enabledCheck, &QCheckBox::setChecked);
    connect(foregroundCheck, &QCheckBox::toggled, this, &OverlaySettingsPage::applyControls);
    connect(unavailableCheck, &QCheckBox::toggled, this, &OverlaySettingsPage::applyControls);
    connect(autoDetectCheck, &QCheckBox::toggled, this, &OverlaySettingsPage::applyControls);
    connect(perGameProfilesCheck, &QCheckBox::toggled, this, &OverlaySettingsPage::applyControls);
    connect(launchRtssCheck, &QCheckBox::toggled, this, &OverlaySettingsPage::applyControls);
    connect(outputModeCombo, &QComboBox::currentIndexChanged, this, &OverlaySettingsPage::applyControls);
    connect(toggleShortcutEdit, &QKeySequenceEdit::editingFinished, this, &OverlaySettingsPage::applyControls);
    connect(editShortcutEdit, &QKeySequenceEdit::editingFinished, this, &OverlaySettingsPage::applyControls);
    connect(launchRtssButton, &QPushButton::clicked, overlayController, &OverlayController::launchRtss);
    connect(removeProfileButton, &QPushButton::clicked, overlayController, &OverlayController::removeActiveProfile);
    connect(previewCheck, &QCheckBox::toggled, overlayController, &OverlayController::setPreviewEnabled);
    connect(editPositionCheck, &QCheckBox::toggled, overlayController, &OverlayController::setEditMode);
    connect(searchEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        for (int row = 0; row < metricList->count(); ++row)
            metricList->item(row)->setHidden(!metricList->item(row)->text().contains(text, Qt::CaseInsensitive));
    });
    connect(metricList, &QListWidget::itemChanged, this, [this] { applyMetricSelection(); });
    connect(metricList, &QListWidget::currentItemChanged, this, [this] { loadCurrentMetricEditor(); });
    connect(metricList->model(), &QAbstractItemModel::rowsMoved, this, [this] { applyMetricSelection(); });
    connect(aliasEdit, &QLineEdit::editingFinished, this, &OverlaySettingsPage::applyCurrentMetricEditor);
    connect(precisionSpin, &QSpinBox::valueChanged, this, [this] { applyCurrentMetricEditor(); });
    connect(itemColorButton, &QPushButton::clicked, this, [this] {
        QListWidgetItem* item = metricList->currentItem(); if (!item) return;
        const QString id = item->data(Qt::UserRole).toString();
        QColor color = working.colors.value(id, working.textColor);
        chooseColor(itemColorButton, color);
        if (color.isValid()) { working.colors[id] = color; controller->applySettings(working); }
    });
    auto changed = [this] { applyControls(); };
    for (QComboBox* combo : {layoutCombo, anchorCombo}) connect(combo, &QComboBox::currentIndexChanged, this, changed);
    for (QSpinBox* value : {columnsSpin, refreshSpin, fontSizeSpin, scaleSpin, paddingSpin,
                             spacingSpin, opacitySpin, offsetXSpin, offsetYSpin})
        connect(value, &QSpinBox::valueChanged, this, changed);
    connect(fontCombo, &QFontComboBox::currentFontChanged, this, changed);
    connect(boldCheck, &QCheckBox::toggled, this, changed);
    connect(outlineCheck, &QCheckBox::toggled, this, changed);
    connect(backgroundColorButton, &QPushButton::clicked, this, [this] { chooseColor(backgroundColorButton, working.backgroundColor); controller->applySettings(working); });
    connect(textColorButton, &QPushButton::clicked, this, [this] { chooseColor(textColorButton, working.textColor); controller->applySettings(working); });
    connect(accentColorButton, &QPushButton::clicked, this, [this] { chooseColor(accentColorButton, working.accentColor); controller->applySettings(working); });

    connect(overlayController, &OverlayController::metricCatalogChanged, this, &OverlaySettingsPage::rebuildMetricList);
    connect(overlayController, &OverlayController::settingsChanged, this, [this](const OverlaySettings& settings) {
        working = settings;
        if (!updating) loadSettings(settings);
    });
    connect(overlayController, &OverlayController::statusChanged, this, [this](const QString& status, bool error) {
        sensorStatus->setText(status); sensorStatus->setProperty("error", error);
        sensorStatus->style()->unpolish(sensorStatus); sensorStatus->style()->polish(sensorStatus);
    });
    connect(overlayController, &OverlayController::targetWindowChanged, this, [this](const GameWindowInfo& window) {
        targetStatus->setText(window.nativeHandle
            ? QString("已附着：%1 · %2 × %3%4").arg(window.processName)
                .arg(window.clientGeometry.width()).arg(window.clientGeometry.height())
                .arg(window.foreground ? " · 前台" : " · 后台")
            : "尚未找到目标窗口；启动游戏后会自动附着。");
    });
    connect(overlayController, &OverlayController::gameDetectionChanged, this,
            [this](const GameDetectionResult& detection) {
        if (detection.processName.isEmpty()) return;
        targetStatus->setText(QString("自动识别：%1%2 · 置信度 %3% · %4")
            .arg(detection.processName,
                 detection.graphicsApi.isEmpty() ? QString{} : " · " + detection.graphicsApi)
            .arg(detection.confidence).arg(detection.reason));
        profileStatus->setText(controller->activeProfileName().isEmpty()
            ? "当前使用全局悬浮配置。"
            : QString("当前独立配置：%1").arg(controller->activeProfileName()));
    });
    connect(overlayController, &OverlayController::compatibilityStatusChanged, this,
            [this](const QString& status, bool error) {
        rtssStatus->setText(status + "\n" + controller->rtssStatusText());
        rtssStatus->setProperty("error", error);
        rtssStatus->style()->unpolish(rtssStatus); rtssStatus->style()->polish(rtssStatus);
    });

    loadSettings(working);
    rebuildMetricList(controller->metricCatalog());
    scanWindows();
}

void OverlaySettingsPage::loadSettings(const OverlaySettings& settings)
{
    updating = true;
    enabledCheck->setChecked(settings.enabled);
    monitoringButton->setChecked(settings.enabled);
    monitoringButton->setText(settings.enabled ? "关闭游戏监测" : "开启游戏监测");
    settingsContainer->setVisible(settings.enabled);
    if (!settings.enabled) {
        previewCheck->setChecked(false);
        editPositionCheck->setChecked(false);
    }
    autoDetectCheck->setChecked(settings.autoDetectTarget);
    perGameProfilesCheck->setChecked(settings.perGameProfiles);
    launchRtssCheck->setChecked(settings.launchRtssAutomatically);
    outputModeCombo->setCurrentIndex(static_cast<int>(settings.outputMode));
    toggleShortcutEdit->setKeySequence(QKeySequence::fromString(settings.toggleOverlayShortcut, QKeySequence::PortableText));
    editShortcutEdit->setKeySequence(QKeySequence::fromString(settings.toggleEditShortcut, QKeySequence::PortableText));
    foregroundCheck->setChecked(settings.onlyWhenTargetForeground);
    unavailableCheck->setChecked(settings.showUnavailable);
    processEdit->setText(settings.targetProcessName);
    processEdit->setEnabled(!settings.autoDetectTarget);
    layoutCombo->setCurrentIndex(static_cast<int>(settings.layout));
    anchorCombo->setCurrentIndex(static_cast<int>(settings.anchor));
    columnsSpin->setValue(settings.gridColumns);
    refreshSpin->setValue(settings.refreshIntervalMs);
    fontCombo->setCurrentFont(QFont(settings.fontFamily));
    fontSizeSpin->setValue(settings.fontSize);
    scaleSpin->setValue(settings.scalePercent);
    paddingSpin->setValue(settings.padding);
    spacingSpin->setValue(settings.spacing);
    opacitySpin->setValue(settings.backgroundOpacity);
    offsetXSpin->setValue(settings.offset.x()); offsetYSpin->setValue(settings.offset.y());
    boldCheck->setChecked(settings.bold); outlineCheck->setChecked(settings.textOutline);
    displayColor(backgroundColorButton, settings.backgroundColor);
    displayColor(textColorButton, settings.textColor);
    displayColor(accentColorButton, settings.accentColor);
    updating = false;
}

void OverlaySettingsPage::rebuildMetricList(const QVector<OverlayMetricDescriptor>& catalog)
{
    const QString selectedId = metricList->currentItem()
        ? metricList->currentItem()->data(Qt::UserRole).toString() : QString{};
    descriptors = catalog;
    QHash<QString, OverlayMetricDescriptor> byId;
    for (const auto& descriptor : descriptors) byId.insert(descriptor.id, descriptor);
    QStringList order = working.metricOrder;
    QStringList remaining;
    for (const auto& descriptor : descriptors)
        if (!order.contains(descriptor.id)) remaining.append(descriptor.id);
    std::sort(remaining.begin(), remaining.end(), [&](const QString& left, const QString& right) {
        const auto a = byId.value(left); const auto b = byId.value(right);
        return (a.category + a.defaultLabel).localeAwareCompare(b.category + b.defaultLabel) < 0;
    });
    order.append(remaining);
    updating = true;
    // 重建过程中会触发 currentItemChanged/itemChanged；统一阻断，避免把尚未建完的列表误存为空配置。
    const QSignalBlocker listBlocker(metricList);
    const QSignalBlocker modelBlocker(metricList->model());
    metricList->clear();
    int selectedRow = -1;
    for (const QString& id : order) {
        if (!byId.contains(id)) continue;
        const auto descriptor = byId.value(id);
        const QString alias = working.aliases.value(id, descriptor.defaultLabel);
        auto* item = new QListWidgetItem(QString("%1  /  %2%3").arg(descriptor.category, alias,
            descriptor.available ? QString{} : "  [暂不可用]"), metricList);
        item->setData(Qt::UserRole, id);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled);
        item->setCheckState(working.metricOrder.contains(id) ? Qt::Checked : Qt::Unchecked);
        item->setToolTip(QString("%1\n单位：%2\nID：%3").arg(descriptor.defaultLabel, descriptor.unit, id));
        if (id == selectedId) selectedRow = metricList->count() - 1;
    }
    if (selectedRow >= 0) metricList->setCurrentRow(selectedRow);
    else if (metricList->count()) metricList->setCurrentRow(0);
    updating = false;
    loadCurrentMetricEditor();
}

void OverlaySettingsPage::applyControls()
{
    if (updating) return;
    working.enabled = enabledCheck->isChecked();
    working.autoDetectTarget = autoDetectCheck->isChecked();
    working.perGameProfiles = perGameProfilesCheck->isChecked();
    working.launchRtssAutomatically = launchRtssCheck->isChecked();
    working.outputMode = static_cast<OverlayOutputMode>(outputModeCombo->currentIndex());
    working.toggleOverlayShortcut = toggleShortcutEdit->keySequence().toString(QKeySequence::PortableText);
    working.toggleEditShortcut = editShortcutEdit->keySequence().toString(QKeySequence::PortableText);
    working.onlyWhenTargetForeground = foregroundCheck->isChecked();
    working.showUnavailable = unavailableCheck->isChecked();
    working.targetProcessName = processEdit->text().trimmed();
    processEdit->setEnabled(!working.autoDetectTarget);
    working.layout = static_cast<OverlayLayoutMode>(layoutCombo->currentIndex());
    working.anchor = static_cast<OverlayAnchor>(anchorCombo->currentIndex());
    working.gridColumns = columnsSpin->value();
    working.refreshIntervalMs = refreshSpin->value();
    working.fontFamily = fontCombo->currentFont().family();
    working.fontSize = fontSizeSpin->value(); working.scalePercent = scaleSpin->value();
    working.padding = paddingSpin->value(); working.spacing = spacingSpin->value();
    working.backgroundOpacity = opacitySpin->value();
    working.offset = {offsetXSpin->value(), offsetYSpin->value()};
    working.bold = boldCheck->isChecked(); working.textOutline = outlineCheck->isChecked();
    controller->applySettings(working);
}

void OverlaySettingsPage::applyMetricSelection()
{
    if (updating) return;
    working.metricOrder.clear();
    for (int row = 0; row < metricList->count(); ++row) {
        QListWidgetItem* item = metricList->item(row);
        if (item->checkState() == Qt::Checked) working.metricOrder.append(item->data(Qt::UserRole).toString());
    }
    controller->applySettings(working);
}

void OverlaySettingsPage::loadCurrentMetricEditor()
{
    updating = true;
    QListWidgetItem* item = metricList->currentItem();
    const QString id = item ? item->data(Qt::UserRole).toString() : QString{};
    OverlayMetricDescriptor descriptor;
    for (const auto& value : descriptors) if (value.id == id) { descriptor = value; break; }
    aliasEdit->setEnabled(item); precisionSpin->setEnabled(item); itemColorButton->setEnabled(item);
    aliasEdit->setText(working.aliases.value(id, descriptor.defaultLabel));
    precisionSpin->setValue(working.precisions.value(id, 1));
    displayColor(itemColorButton, working.colors.value(id, working.textColor));
    updating = false;
}

void OverlaySettingsPage::applyCurrentMetricEditor()
{
    if (updating || !metricList->currentItem()) return;
    const QString id = metricList->currentItem()->data(Qt::UserRole).toString();
    QString defaultLabel;
    for (const auto& descriptor : descriptors) if (descriptor.id == id) { defaultLabel = descriptor.defaultLabel; break; }
    const QString alias = aliasEdit->text().trimmed();
    if (alias.isEmpty() || alias == defaultLabel) working.aliases.remove(id);
    else working.aliases[id] = alias;
    working.precisions[id] = precisionSpin->value();
    controller->applySettings(working);
    rebuildMetricList(descriptors);
}

void OverlaySettingsPage::scanWindows()
{
    const QString current = processEdit->text();
    runningWindowsCombo->clear();
    runningWindowsCombo->addItem("选择正在运行的窗口…", QString{});
    const auto windows = controller->visibleGameWindows();
    for (const auto& window : windows) {
        const auto image = FrameLab::windowIcon(window.nativeHandle, window.processId);
        runningWindowsCombo->addItem(QIcon(QPixmap::fromImage(image)), QString("%1 · %2").arg(window.processName,
            window.title.isEmpty() ? "无标题窗口" : window.title.left(45)), window.processName);
        runningWindowsCombo->setItemData(runningWindowsCombo->count() - 1,
            FrameLab::windowIconUrl(image), Qt::UserRole + 1);
    }
    processEdit->setText(current);
}

void OverlaySettingsPage::chooseColor(QPushButton* button, QColor& target)
{
    const QColor chosen = QColorDialog::getColor(target, this, "选择悬浮窗颜色",
        QColorDialog::ShowAlphaChannel | QColorDialog::DontUseNativeDialog);
    if (!chosen.isValid()) return;
    target = chosen; displayColor(button, chosen);
}

void OverlaySettingsPage::displayColor(QPushButton* button, const QColor& color)
{
    button->setProperty("selectedColor", color.name(QColor::HexArgb));
    button->setStyleSheet(QString("background:%1;color:%2;border:1px solid #68809d;")
        .arg(color.name(QColor::HexArgb), color.lightness() > 130 ? "#07101c" : "#f4f8ff"));
}
