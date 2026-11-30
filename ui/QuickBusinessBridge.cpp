#include "QuickBusinessBridge.h"
#include "../mainwindow.h"
#include "FrameTimeChartWidget.h"
#include "BenchmarkEnvironmentWidget.h"
#include "overlay/OverlayController.h"
#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QFontComboBox>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QSpinBox>
#include <QLineSeries>
#include <QChart>
#include <QValueAxis>
#include <QFontDatabase>
#include <QScreen>
#include <QWindow>
#include <QBuffer>
#include <QGuiApplication>

namespace {
bool allowed(const QString& name)
{
    // 明确限定页面控件，登录密码、令牌、数据库凭据绝不进入 QML 快照。
    static const QStringList game{
        "captureStateLabel", "sourceModeCombo", "processNameEdit", "startCaptureButton",
        "stopCaptureButton", "presentMonPathEdit", "browsePresentMonButton", "captureHintLabel",
        "averageFpsValueLabel", "frameTimeValueLabel", "onePercentLowValueLabel",
        "startBenchmarkButton", "stopBenchmarkButton", "benchmarkProgressLabel", "benchmarkProgressBar",
        "benchmarkResultLabel", "exportCsvButton", "historyBrowseButton",
        "editEnvironmentButton", "environmentSummaryLabel", "historyCompareButton",
        "detectGameConfigurationButton", "gameConfigurationStatus"};
    static const QStringList other{
        "resultScoreCaption", "resultScoreValue", "resultAverageFpsValue", "resultDisplayedFpsValue",
        "resultDisplayedMinFpsValue", "resultDisplayedMaxFpsValue",
        "resultOnePercentLowValue", "resultZeroPointOnePercentLowValue", "resultMinFpsValue", "resultMaxFpsValue",
        "resultAverageFrameTimeValue", "resultP95Value", "resultP99Value", "resultFrameCountValue",
        "resultDurationValue", "resultTrustLabel", "resultFinishReasonLabel",
        "overlayEnabledCheck", "overlayForegroundCheck", "overlayUnavailableCheck", "overlayPreviewCheck",
        "overlayEditPositionCheck", "overlayTargetProcessEdit", "overlayRunningWindowsCombo", "overlayScanWindowsButton",
        "overlayTargetStatus", "overlaySensorStatus", "overlayMonitoringStatus", "overlayOutputModeCombo", "overlayToggleShortcutEdit",
        "overlayEditShortcutEdit", "overlayLaunchRtssButton", "overlayRemoveProfileButton", "overlayRtssStatus",
        "overlayProfileStatus", "overlayOutputStatus", "overlayRestoreOutputButton", "overlayMetricSearchEdit", "overlayMetricAliasEdit", "overlayMetricPrecisionSpin",
        "overlayMetricColorButton", "overlayLayoutCombo", "overlayAutoDetectCheck", "overlayPerGameProfilesCheck",
        "overlayLaunchRtssCheck", "overlayColumnsSpin", "overlayAnchorCombo", "overlayOffsetXSpin", "overlayOffsetYSpin",
        "overlayRefreshSpin", "overlayFontCombo", "overlayFontSizeSpin", "overlayScaleSpin", "overlayPaddingSpin",
        "overlaySpacingSpin", "overlayOpacitySpin", "overlayBoldCheck", "overlayOutlineCheck",
        "overlayBackgroundColorButton", "overlayTextColorButton", "overlayAccentColorButton"
    };
    return game.contains(name) || other.contains(name);
}
}

QuickBusinessBridge::QuickBusinessBridge(MainWindow* owner, QObject* parent)
    : QObject(parent), controller(owner)
{
    setObjectName("quickBusinessBridge");
    // 这是业务值的采样间隔，不是动画帧率；绘制仍跟随显示器 VSync。
    sampleTimer.setInterval(100);
    connect(&sampleTimer, &QTimer::timeout, this, &QuickBusinessBridge::refresh);
}
QWidget* QuickBusinessBridge::control(const QString& name) const
{
    return controller && allowed(name) ? controller->findChild<QWidget*>(name) : nullptr;
}
void QuickBusinessBridge::setActivePage(int page)
{
    activePage = page;
    sampledControls.clear();
    if (page && page!=5) sampleTimer.start(); else sampleTimer.stop();
    refresh();
}
void QuickBusinessBridge::refresh()
{
    if (!controller || !activePage || activePage==5) return;
    // 保留非当前页快照：清空共享模型会让隐藏下拉框和列表反复销毁/创建。
    QVariantMap next = snapshot;
    if(sampledControls.isEmpty())
        for(auto* widget:controller->findChildren<QWidget*>())
            if(allowed(widget->objectName()))sampledControls.append(widget);
    for (const auto& cached : sampledControls) {
        auto* widget=cached.data();if(!widget)continue;
        const QString name = widget->objectName();
        if (!allowed(name)) continue;
        if ((activePage == 2 || activePage == 4) && !name.startsWith("overlay")) continue;
        if (activePage == 1 && name.startsWith("overlay")) continue;
        QVariantMap value{{"enabled", widget->isEnabled()}, {"shown", !widget->isHidden()},
            {"tooltip", widget->toolTip()}, {"error", widget->property("error").toBool()}};
        if (auto* label = qobject_cast<QLabel*>(widget)) value.insert("text", label->text());
        else if (auto* line = qobject_cast<QLineEdit*>(widget)) {
            // 不收集未命名的对话框输入。
            value.insert("text", line->text()); value.insert("placeholder", line->placeholderText());
            value.insert("maxLength", line->maxLength());
        } else if (auto* spin = qobject_cast<QSpinBox*>(widget)) {
            value.insert("value", spin->value()); value.insert("minimum", spin->minimum());
            value.insert("maximum", spin->maximum()); value.insert("step", spin->singleStep());
            value.insert("suffix", spin->suffix());
        } else if (auto* combo = qobject_cast<QComboBox*>(widget)) {
            QStringList options, icons;
            for (int i = 0; i < combo->count(); ++i) {
                options.append(combo->itemText(i));
                icons.append(combo->itemData(i, Qt::UserRole + 1).toString());
            }
            value.insert("options", options); value.insert("index", combo->currentIndex());
            if (name == "overlayRunningWindowsCombo") value.insert("icons", icons);
        } else if (auto* key = qobject_cast<QKeySequenceEdit*>(widget)) {
            value.insert("text", key->keySequence().toString(QKeySequence::PortableText));
        } else if (auto* button = qobject_cast<QAbstractButton*>(widget)) {
            value.insert("text", button->text()); value.insert("checked", button->isChecked());
            value.insert("color", button->property("selectedColor"));
            const QColor selected(button->property("selectedColor").toString());
            value.insert("colorText", selected.isValid() && selected.lightness() < 130 ? "#ffffff" : "#49305f");
        } else if (auto* progress = qobject_cast<QProgressBar*>(widget)) {
            value.insert("value", progress->value()); value.insert("minimum", progress->minimum());
            value.insert("maximum", progress->maximum());
        } else continue;
        next.insert(name, value);
    }
    if (activePage == 1) {
        if(auto* editor=controller->findChild<BenchmarkEnvironmentWidget*>()) {
            next.insert("gameConfiguration",editor->configurationSnapshot());
            const auto environment=editor->snapshot();
            next.insert("testEnvironment",QVariantMap{{"cpu",environment.cpuName},{"gpu",environment.gpuName}});
        }
        auto* result = controller->findChild<QWidget*>("benchmarkResultView");
        next.insert("hasResult", result && !result->isHidden());
        next.insert("hardwarePlots",controller->benchmarkHardwarePlots());
        if (auto* view=static_cast<FrameTimeChartWidget*>(controller->findChild<QChartView*>("frameTimeChartWidget"))) {
            const auto original=view->curveSnapshot();
            next.insert("curve",original);
            next.insert("displayedCurve",controller->benchmarkDisplayTrend(original));
        }
    }
    if (activePage == 2) {
        QVariantList metrics;
        QHash<QString, OverlayMetricDescriptor> descriptors;
        if (auto* overlay = controller->findChild<OverlayController*>())
            for (const auto& descriptor : overlay->metricCatalog()) descriptors.insert(descriptor.id, descriptor);
        if (auto* list = controller->findChild<QListWidget*>("overlayMetricList")) {
            for (int row = 0; row < list->count(); ++row) {
                auto* item = list->item(row);
                const QString id = item->data(Qt::UserRole).toString();
                const auto descriptor = descriptors.value(id);
                // 内置帧/进程指标有固定ID；硬件指标的类型由传感器元数据提供。
                const QString group = id.startsWith("frame.") ? "帧率与帧时间"
                    : id.startsWith("process.") ? "游戏进程"
                    : descriptor.group.isEmpty() ? "其他" : descriptor.group;
                metrics.append(QVariantMap{{"row", row}, {"id", item->data(Qt::UserRole)},
                    {"group", group}, {"category", descriptor.category}, {"label", descriptor.defaultLabel},
                    {"subcategory", descriptor.subcategory.isEmpty() ? QStringLiteral("基础指标") : descriptor.subcategory},
                    {"device", descriptor.device}, {"perCore", descriptor.perCore},
                    {"unit", descriptor.unit}, {"available", descriptor.available},
                    {"text", item->text()}, {"checked", item->checkState() == Qt::Checked},
                    {"selected", list->currentRow() == row}, {"hidden", item->isHidden()}, {"tooltip", item->toolTip()}});
            }
        }
        next.insert("metrics", metrics);
        if (auto* overlay = controller->findChild<OverlayController*>()) {
            QVariantList items;
            for (const auto& item : overlay->previewItems()) items.append(QVariantMap{
                {"id",item.id},{"label",item.label},{"value",item.value},{"unit",item.unit},
                {"color",item.color.name(QColor::HexArgb)},{"available",item.available}});
            const auto s = overlay->settings();
            next.insert("overlayPreviewItems", items);
            next.insert("overlayPreviewStyle", QVariantMap{{"layout",int(s.layout)},{"columns",s.gridColumns},
                {"fontFamily",s.fontFamily},{"fontSize",s.fontSize},{"scale",s.scalePercent},
                {"padding",s.padding},{"spacing",s.spacing},{"bold",s.bold},{"outline",s.textOutline},
                {"background",s.backgroundColor.name(QColor::HexRgb)},{"opacity",s.backgroundOpacity},
                {"accent",s.accentColor.name(QColor::HexArgb)},{"anchor",int(s.anchor)},
                {"offsetX",s.offset.x()},{"offsetY",s.offset.y()},{"radius",s.cornerRadius}});
        }
    }
    if (next != snapshot) {
        const bool metricChange = next.value("metrics") != snapshot.value("metrics");
        snapshot = next;
        // 大列表只在自身内容变化时更新，不随状态文字/曲线采样重置滚动位置。
        if (metricChange) emit metricsChanged();
        emit dataChanged();
    }
}
bool QuickBusinessBridge::click(const QString& name)
{
    auto* button = qobject_cast<QAbstractButton*>(control(name));
    if (!button || !button->isEnabled()) return false;
    button->click(); refresh(); return true;
}
bool QuickBusinessBridge::edit(const QString& name, const QVariant& value)
{
    QWidget* widget = control(name);
    if (!widget || !widget->isEnabled()) return false;
    if (auto* line = qobject_cast<QLineEdit*>(widget)) {
        line->setText(value.toString().left(line->maxLength()));
        QMetaObject::invokeMethod(line, "editingFinished", Qt::DirectConnection);
    } else if (auto* check = qobject_cast<QCheckBox*>(widget)) check->setChecked(value.toBool());
    else if (auto* spin = qobject_cast<QSpinBox*>(widget)) spin->setValue(value.toInt());
    else if (auto* combo = qobject_cast<QComboBox*>(widget)) {
        const int index = value.toInt();
        if (index < 0 || index >= combo->count()) return false;
        combo->setCurrentIndex(index);
        QMetaObject::invokeMethod(combo, "activated", Qt::DirectConnection, Q_ARG(int, index));
    } else if (auto* key = qobject_cast<QKeySequenceEdit*>(widget)) {
        const auto sequence = QKeySequence::fromString(value.toString(), QKeySequence::PortableText);
        if (sequence.count() > 1 || (!value.toString().trimmed().isEmpty() && sequence.isEmpty())) return false;
        key->setKeySequence(sequence);
        QMetaObject::invokeMethod(key, "editingFinished", Qt::DirectConnection);
    } else return false;
    refresh(); return true;
}
void QuickBusinessBridge::selectMetric(int row)
{
    if (auto* list = controller->findChild<QListWidget*>("overlayMetricList")) {
        if (row >= 0 && row < list->count()) list->setCurrentRow(row);
    }
    refresh();
}
void QuickBusinessBridge::checkMetric(int row, bool checked)
{
    if (auto* list = controller->findChild<QListWidget*>("overlayMetricList")) {
        if (row >= 0 && row < list->count()) list->item(row)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    }
    refresh();
}
void QuickBusinessBridge::checkMetrics(const QStringList& ids, bool checked)
{
    auto* overlay = controller->findChild<OverlayController*>();
    if (!overlay) return;
    auto s = overlay->settings();
    // 一次批量修改只保存一次，避免百项全选产生百次磁盘写入/目标枚举。
    QHash<QString,bool> available;
    for (const auto& m : overlay->metricCatalog()) available.insert(m.id,m.available);
    for (const auto& id : ids) {
        if (!available.contains(id)) continue;
        if (checked && available.value(id) && !s.metricOrder.contains(id)) s.metricOrder.append(id);
        else if (!checked) s.metricOrder.removeAll(id);
    }
    s.hardwareDefaultsApplied = true;
    overlay->applySettings(s); refresh();
}
bool QuickBusinessBridge::setOverlayColor(const QString& name, const QString& text)
{
    const QColor color(text);
    auto* overlay = controller->findChild<OverlayController*>();
    if (!overlay || !color.isValid()) return false;
    auto s = overlay->settings();
    if (name == "overlayBackgroundColorButton") {
        s.backgroundColor = color; s.backgroundColor.setAlpha(255);
        s.backgroundOpacity = qRound(color.alphaF()*100); // 唯一不透明度来源。
    } else if (name == "overlayTextColorButton") s.textColor = color;
    else if (name == "overlayAccentColorButton") s.accentColor = color;
    else if (name == "overlayMetricColorButton") {
        auto* list = controller->findChild<QListWidget*>("overlayMetricList");
        if (!list || !list->currentItem()) return false;
        s.colors[list->currentItem()->data(Qt::UserRole).toString()] = color;
    } else return false;
    overlay->applySettings(s); refresh(); return true;
}
void QuickBusinessBridge::applyOverlayStyle(int index)
{
    auto* overlay = controller->findChild<OverlayController*>();
    if (!overlay || index < 0 || index > 3) return;
    auto s = overlay->settings();
    s.layout = index == 1 ? OverlayLayoutMode::Vertical : index == 2 ? OverlayLayoutMode::Grid : OverlayLayoutMode::Horizontal;
    s.gridColumns = 2; s.fontSize = 14; s.padding = index == 2 ? 6 : 12;
    s.spacing = 6; s.backgroundOpacity = index == 3 ? 0 : 72;
    s.fontFamily = QStringLiteral("Microsoft YaHei UI"); s.scalePercent = 100;
    s.backgroundColor = QColor("#171522"); s.accentColor = QColor("#d5c3ff");
    s.bold = true; s.textOutline = true;
    overlay->applySettings(s); refresh();
}
QVariantMap QuickBusinessBridge::beginOverlayPreview()
{
    QScreen* screen = workspaceWindow ? workspaceWindow->screen() : QGuiApplication::primaryScreen();
    if (!screen) return {};
    // 只截取一次，低分辨率三遍盒式模糊近似高斯；原图不落盘也不进入业务快照。
    QImage image = screen->grabWindow(0).toImage().scaledToWidth(480,Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32);
    if (image.isNull()) return {};
    for (int pass=0;pass<3;++pass) for (int axis=0;axis<2;++axis) {
        QImage out(image.size(),image.format());
        for (int y=0;y<image.height();++y) for(int x=0;x<image.width();++x) {
            int r=0,g=0,b=0;
            for(int d=-5;d<=5;++d) {
                const QRgb p=image.pixel(qBound(0,x+(axis==0?d:0),image.width()-1),qBound(0,y+(axis==1?d:0),image.height()-1));
                r+=qRed(p);g+=qGreen(p);b+=qBlue(p);
            }
            out.setPixel(x,y,qRgb(r/11,g/11,b/11));
        }
        image=out;
    }
    QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); image.save(&buffer,"PNG");
    const QRect area=screen->geometry();
    if (auto* overlay=controller->findChild<OverlayController*>()) overlay->setSettingsPreviewActive(true);
    return {{"screen",QVariant::fromValue(screen)},{"x",area.x()},{"y",area.y()},{"width",area.width()},{"height",area.height()},
        {"image",QStringLiteral("data:image/png;base64,")+QString::fromLatin1(bytes.toBase64())}};
}
void QuickBusinessBridge::endOverlayPreview()
{
    if (auto* overlay=controller->findChild<OverlayController*>()) overlay->setSettingsPreviewActive(false);
}
void QuickBusinessBridge::saveOverlayPosition(int x,int y,int width,int height,int areaWidth,int areaHeight)
{
    auto* overlay=controller->findChild<OverlayController*>();
    if (!overlay || width<=0 || height<=0 || areaWidth<=0 || areaHeight<=0) return;
    auto s=overlay->settings(); const int anchor=int(s.anchor),col=anchor%3,row=anchor/3;
    const int baseX=col==0?0:col==1?(areaWidth-width)/2:areaWidth-width;
    const int baseY=row==0?0:row==1?(areaHeight-height)/2:areaHeight-height;
    s.offset={col==2?baseX-x:x-baseX,row==2?baseY-y:y-baseY};
    overlay->applySettings(s); refresh();
}
bool QuickBusinessBridge::moveMetric(int from, int to)
{
    auto* list = controller->findChild<QListWidget*>("overlayMetricList");
    if (!list || from < 0 || to < 0 || from >= list->count() || to >= list->count() || from == to) return false;
    // 使用原模型的移动信号，继续走已有排序保存流程。
    const bool moved = list->model()->moveRow(QModelIndex(), from, QModelIndex(), to + (to > from ? 1 : 0));
    refresh(); return moved;
}
