#include "GameDetectionService.h"

#include <QFileInfo>
#include <QSet>

bool GameDetectionService::isExcludedProcess(const QString& processName)
{
    static const QSet<QString> excluded = {
        "explorer.exe", "dwm.exe", "shellexperiencehost.exe", "searchhost.exe",
        "startmenuexperiencehost.exe", "applicationframehost.exe", "qtcreator.exe",
        "qtrealtimeperformancemonitor.exe", "rtss.exe", "steam.exe", "epicgameslauncher.exe",
        "chrome.exe", "msedge.exe", "firefox.exe", "discord.exe", "chatgpt.exe",
        "hipstray.exe", "codex-computer-use.exe", "codex-computer-use-swift.exe",
        "pcsuite.exe", "kook.exe", "textinputhost.exe", "nahimic3.exe"
    };
    return excluded.contains(QFileInfo(processName).fileName().toLower());
}

GameDetectionResult GameDetectionService::detect(const QString& configuredProcess,
                                                 bool automatic,
                                                 const QVector<GameWindowInfo>& windows,
                                                 const QVector<RtssApplicationInfo>& rtssApplications)
{
    const QString configured = QFileInfo(configuredProcess.trimmed()).fileName();
    GameDetectionResult best;
    int bestScore = -1;
    auto matchingWindow = [&](quint32 processId, const QString& name) {
        for (const auto& window : windows)
            // 已有PID时绝不退回同名匹配，避免把另一实例的窗口附给当前采集进程。
            if (processId ? window.processId == processId
                          : window.processName.compare(name, Qt::CaseInsensitive) == 0) return window;
        return GameWindowInfo{};
    };

    for (const auto& app : rtssApplications) {
        if (!app.processId || isExcludedProcess(app.executableName)) continue;
        // 手动指定是身份约束，不是评分加分；无关前台进程不能达到门槛后冒名顶替。
        const bool configuredMatch = !configured.isEmpty()
            && app.executableName.compare(configured, Qt::CaseInsensitive) == 0;
        if (!automatic && !configuredMatch) continue;
        GameWindowInfo window = matchingWindow(app.processId, app.executableName);
        // RTSS只记录它最后跟踪到的前台3D应用；另一款未被挂钩的游戏成为前台后，
        // 这个标记仍可能停在旧游戏。已有原生窗口时必须服从Windows实际前台状态。
        const bool foreground = window.processId ? window.foreground : app.foreground;
        // RTSS 表包含普通宿主；没有图形 API 证据时不自动启动游戏监测。
        if (automatic && (app.graphicsApi.isEmpty() || app.graphicsApi.contains("未知")
            || app.graphicsApi.contains("unknown", Qt::CaseInsensitive))) continue;
        // RTSS会跟踪普通桌面工具。首次自动选择需要大型游戏窗口，或无可见窗口的前台3D证据。
        // 切后台后的已选游戏由控制器保持，不从后台小工具中随意挑一个新目标。
        if (automatic && !window.fullscreenLike
            && (window.nativeHandle || !foreground)) continue;
        int score = 70 + (foreground ? 80 : 0) + (!automatic ? 100 : 0);
        if (window.foreground) score += 30;
        if (window.fullscreenLike) score += 20;
        if (score > bestScore) {
            best.window = window;
            if (!best.window.processId) best.window.foreground = foreground;
            best.processId = app.processId;
            best.processName = QFileInfo(app.executableName).fileName();
            best.graphicsApi = app.graphicsApi;
            best.reason = foreground ? QStringLiteral("RTSS 正在跟踪前台 3D 应用")
                                         : QStringLiteral("RTSS 正在跟踪该 3D 应用");
            best.confidence = qMin(score, 100);
            best.rtssTracked = true;
            bestScore = score;
        }
    }

    for (const auto& window : windows) {
        if (isExcludedProcess(window.processName)) continue;
        const bool configuredMatch = !automatic && !configured.isEmpty()
            && window.processName.compare(configured, Qt::CaseInsensitive) == 0;
        if (!automatic && !configuredMatch) continue;
        // 没有 RTSS 3D 证据时只接受用户明确指定或前台全屏窗口，避免把普通浏览器/工具误认成游戏。
        if (automatic && (!window.foreground || !window.fullscreenLike)) continue;
        int score = configuredMatch ? 80 : 20;
        // 前台大型游戏即使尚未被RTSS跟踪，也应胜过后台3D程序。
        if (window.foreground) score += automatic ? 135 : 35;
        if (window.fullscreenLike) score += 15;
        if (score <= bestScore) continue;
        best.window = window;
        best.processId = window.processId;
        best.processName = window.processName;
        best.graphicsApi.clear();
        best.reason = configuredMatch ? QStringLiteral("匹配用户指定的游戏进程")
                                      : QStringLiteral("自动选择前台大型窗口");
        best.confidence = qMin(score, 100);
        best.rtssTracked = false;
        bestScore = score;
    }
    return best;
}
