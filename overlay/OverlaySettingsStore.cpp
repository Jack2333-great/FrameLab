#include "OverlaySettingsStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
QJsonObject colorsToJson(const QHash<QString, QColor>& values)
{
    QJsonObject result;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        if (it.value().isValid()) result[it.key()] = it.value().name(QColor::HexArgb);
    return result;
}

QJsonObject stringsToJson(const QHash<QString, QString>& values)
{
    QJsonObject result;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        if (!it.value().trimmed().isEmpty()) result[it.key()] = it.value();
    return result;
}

QJsonObject integersToJson(const QHash<QString, int>& values)
{
    QJsonObject result;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        result[it.key()] = qBound(0, it.value(), 3);
    return result;
}

QString profileKey(const QString& processName)
{
    return QFileInfo(processName.trimmed()).fileName().toLower();
}

OverlaySettings settingsFromJson(const QJsonObject& root, const OverlaySettings& defaults)
{
    OverlaySettings settings = defaults;
    settings.enabled = root.value("enabled").toBool(settings.enabled);
    settings.targetProcessName = root.value("targetProcessName").toString(settings.targetProcessName);
    settings.autoDetectTarget = root.value("autoDetectTarget").toBool(settings.autoDetectTarget);
    settings.perGameProfiles = root.value("perGameProfiles").toBool(settings.perGameProfiles);
    settings.outputMode = static_cast<OverlayOutputMode>(qBound(0, root.value("outputMode").toInt(static_cast<int>(settings.outputMode)), 2));
    settings.launchRtssAutomatically = root.value("launchRtssAutomatically").toBool(settings.launchRtssAutomatically);
    settings.toggleOverlayShortcut = root.value("toggleOverlayShortcut").toString(settings.toggleOverlayShortcut);
    settings.toggleEditShortcut = root.value("toggleEditShortcut").toString(settings.toggleEditShortcut);
    settings.onlyWhenTargetForeground = root.value("onlyWhenTargetForeground").toBool(settings.onlyWhenTargetForeground);
    settings.showUnavailable = root.value("showUnavailable").toBool(settings.showUnavailable);
    settings.refreshIntervalMs = qBound(200, root.value("refreshIntervalMs").toInt(settings.refreshIntervalMs), 5000);
    settings.layout = static_cast<OverlayLayoutMode>(qBound(0, root.value("layout").toInt(static_cast<int>(settings.layout)), 2));
    settings.gridColumns = qBound(1, root.value("gridColumns").toInt(settings.gridColumns), 12);
    settings.anchor = static_cast<OverlayAnchor>(qBound(0, root.value("anchor").toInt(static_cast<int>(settings.anchor)), 8));
    settings.offset = {root.value("offsetX").toInt(settings.offset.x()), root.value("offsetY").toInt(settings.offset.y())};
    settings.scalePercent = qBound(50, root.value("scalePercent").toInt(settings.scalePercent), 250);
    settings.fontFamily = root.value("fontFamily").toString(settings.fontFamily);
    settings.fontSize = qBound(8, root.value("fontSize").toInt(settings.fontSize), 48);
    settings.bold = root.value("bold").toBool(settings.bold);
    settings.padding = qBound(0, root.value("padding").toInt(settings.padding), 48);
    settings.spacing = qBound(0, root.value("spacing").toInt(settings.spacing), 36);
    settings.cornerRadius = qBound(0, root.value("cornerRadius").toInt(settings.cornerRadius), 30);
    settings.backgroundOpacity = qBound(0, root.value("backgroundOpacity").toInt(settings.backgroundOpacity), 100);
    const QColor background(root.value("backgroundColor").toString(settings.backgroundColor.name(QColor::HexArgb)));
    const QColor text(root.value("textColor").toString(settings.textColor.name(QColor::HexArgb)));
    const QColor accent(root.value("accentColor").toString(settings.accentColor.name(QColor::HexArgb)));
    const QColor outline(root.value("outlineColor").toString(settings.outlineColor.name(QColor::HexArgb)));
    if (background.isValid()) settings.backgroundColor = background;
    if (text.isValid()) settings.textColor = text;
    if (accent.isValid()) settings.accentColor = accent;
    if (outline.isValid()) settings.outlineColor = outline;
    settings.textOutline = root.value("textOutline").toBool(settings.textOutline);
    settings.hardwareDefaultsApplied = root.value("hardwareDefaultsApplied").toBool(settings.hardwareDefaultsApplied);

    const QJsonArray order = root.value("metricOrder").toArray();
    if (!order.isEmpty()) {
        settings.metricOrder.clear();
        for (const QJsonValue& value : order) {
            const QString id = value.toString().trimmed();
            if (!id.isEmpty() && !settings.metricOrder.contains(id)) settings.metricOrder.append(id);
        }
    }
    if (!root.value("displayedFpsPreferenceSet").toBool() && !settings.metricOrder.contains("frame.displayedFps")) {
        const auto original = settings.metricOrder.indexOf("frame.currentFps");
        if (original >= 0) settings.metricOrder.insert(original + 1, "frame.displayedFps");
    }
    if (!root.value("latencyPreferenceSet").toBool() && !settings.metricOrder.contains("frame.latency")) {
        const auto fps = settings.metricOrder.indexOf("frame.displayedFps");
        if (fps >= 0) settings.metricOrder.insert(fps + 1, "frame.latency");
    }
    settings.aliases.clear();
    const QJsonObject aliases = root.value("aliases").toObject();
    for (auto it = aliases.begin(); it != aliases.end(); ++it) settings.aliases[it.key()] = it.value().toString();
    settings.colors.clear();
    const QJsonObject colors = root.value("colors").toObject();
    for (auto it = colors.begin(); it != colors.end(); ++it) {
        const QColor color(it.value().toString());
        if (color.isValid()) settings.colors[it.key()] = color;
    }
    settings.precisions.clear();
    const QJsonObject precisions = root.value("precisions").toObject();
    for (auto it = precisions.begin(); it != precisions.end(); ++it)
        settings.precisions[it.key()] = qBound(0, it.value().toInt(1), 3);
    return settings;
}

QJsonObject settingsToJson(const OverlaySettings& settings)
{
    QJsonObject root;
    root["enabled"] = settings.enabled;
    root["targetProcessName"] = settings.targetProcessName.trimmed();
    root["autoDetectTarget"] = settings.autoDetectTarget;
    root["perGameProfiles"] = settings.perGameProfiles;
    root["outputMode"] = static_cast<int>(settings.outputMode);
    root["launchRtssAutomatically"] = settings.launchRtssAutomatically;
    root["toggleOverlayShortcut"] = settings.toggleOverlayShortcut;
    root["toggleEditShortcut"] = settings.toggleEditShortcut;
    root["onlyWhenTargetForeground"] = settings.onlyWhenTargetForeground;
    root["showUnavailable"] = settings.showUnavailable;
    root["displayedFpsPreferenceSet"] = true;
    root["latencyPreferenceSet"] = true;
    root["refreshIntervalMs"] = qBound(200, settings.refreshIntervalMs, 5000);
    root["layout"] = static_cast<int>(settings.layout);
    root["gridColumns"] = qBound(1, settings.gridColumns, 12);
    root["anchor"] = static_cast<int>(settings.anchor);
    root["offsetX"] = settings.offset.x(); root["offsetY"] = settings.offset.y();
    root["scalePercent"] = qBound(50, settings.scalePercent, 250);
    root["fontFamily"] = settings.fontFamily;
    root["fontSize"] = qBound(8, settings.fontSize, 48);
    root["bold"] = settings.bold;
    root["padding"] = qBound(0, settings.padding, 48);
    root["spacing"] = qBound(0, settings.spacing, 36);
    root["cornerRadius"] = qBound(0, settings.cornerRadius, 30);
    root["backgroundOpacity"] = qBound(0, settings.backgroundOpacity, 100);
    root["backgroundColor"] = settings.backgroundColor.name(QColor::HexArgb);
    root["textColor"] = settings.textColor.name(QColor::HexArgb);
    root["accentColor"] = settings.accentColor.name(QColor::HexArgb);
    root["outlineColor"] = settings.outlineColor.name(QColor::HexArgb);
    root["textOutline"] = settings.textOutline;
    root["hardwareDefaultsApplied"] = settings.hardwareDefaultsApplied;
    QJsonArray order;
    for (const QString& id : settings.metricOrder) order.append(id);
    root["metricOrder"] = order;
    root["aliases"] = stringsToJson(settings.aliases);
    root["colors"] = colorsToJson(settings.colors);
    root["precisions"] = integersToJson(settings.precisions);
    return root;
}

QJsonObject readRoot(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    return document.isObject() ? document.object() : QJsonObject{};
}

bool writeRoot(const QString& path, const QJsonObject& root, QString* error)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)
        || file.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) < 0
        || !file.commit()) {
        if (error) *error = file.errorString();
        return false;
    }
    return true;
}
}

OverlaySettingsStore::OverlaySettingsStore(const QString& filePath)
{
    if (!filePath.isEmpty()) settingsPath = filePath;
    else {
        const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
        settingsPath = QDir(directory).filePath("frame-lab-overlay.json");
    }
}

OverlaySettings OverlaySettingsStore::load(QStringList* warnings) const
{
    OverlaySettings settings;
    QFile file(settingsPath);
    if (!file.exists()) return settings;
    if (!file.open(QIODevice::ReadOnly)) {
        if (warnings) warnings->append("无法读取悬浮窗设置：" + file.errorString());
        return settings;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!document.isObject()) {
        if (warnings) warnings->append("悬浮窗设置已损坏，已恢复默认值。" + parseError.errorString());
        return settings;
    }
    return settingsFromJson(document.object(), settings);
}

bool OverlaySettingsStore::save(const OverlaySettings& settings, QString* error) const
{
    const QJsonObject oldRoot = readRoot(settingsPath);
    QJsonObject root = settingsToJson(settings);
    root["formatVersion"] = 2;
    if (oldRoot.value("profiles").isObject()) root["profiles"] = oldRoot.value("profiles");
    return writeRoot(settingsPath, root, error);
}

OverlaySettings OverlaySettingsStore::loadForProcess(const QString& processName,
                                                      QStringList* warnings) const
{
    const OverlaySettings global = load(warnings);
    const QString key = profileKey(processName);
    if (key.isEmpty()) return global;
    const QJsonObject profile = readRoot(settingsPath).value("profiles").toObject().value(key).toObject();
    return profile.isEmpty() ? global : settingsFromJson(profile, global);
}

bool OverlaySettingsStore::saveForProcess(const QString& processName,
                                          const OverlaySettings& settings, QString* error) const
{
    const QString key = profileKey(processName);
    if (key.isEmpty()) {
        if (error) *error = QStringLiteral("游戏进程名为空，无法保存独立配置。");
        return false;
    }
    QJsonObject root = readRoot(settingsPath);
    if (root.isEmpty()) root = settingsToJson(OverlaySettings{});
    root["formatVersion"] = 2;
    QJsonObject profiles = root.value("profiles").toObject();
    QJsonObject profile = settingsToJson(settings);
    profile["profileProcessName"] = QFileInfo(processName).fileName();
    profiles[key] = profile;
    root["profiles"] = profiles;
    return writeRoot(settingsPath, root, error);
}

QStringList OverlaySettingsStore::profileProcessNames() const
{
    QStringList result;
    const QJsonObject profiles = readRoot(settingsPath).value("profiles").toObject();
    for (auto it = profiles.begin(); it != profiles.end(); ++it)
        result.append(it.value().toObject().value("profileProcessName").toString(it.key()));
    result.sort(Qt::CaseInsensitive);
    return result;
}

bool OverlaySettingsStore::removeProfile(const QString& processName, QString* error) const
{
    QJsonObject root = readRoot(settingsPath);
    QJsonObject profiles = root.value("profiles").toObject();
    profiles.remove(profileKey(processName));
    root["profiles"] = profiles;
    return writeRoot(settingsPath, root, error);
}
