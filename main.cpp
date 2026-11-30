#include "mainwindow.h"
#include "ui/AppIcon.h"
#include "ui/QuickWorkspaceWindow.h"
#include "ui/DiagnosticLog.h"
#include "core/BenchmarkProvenance.h"
#include "overlay/OverlayController.h"

#include <QApplication>
#include <QSGRendererInterface>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QSaveFile>
#include <QTimer>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QQmlError>
#ifdef Q_OS_WIN
#include "tools/PermissionHost/Authorization.h"
#endif

int main(int argc, char *argv[])
{
    bool startupProbe = false;
    for (int index = 1; index < argc; ++index) if (QByteArray(argv[index]) == "--check-startup") startupProbe = true;
#ifdef Q_OS_WIN
    if (FrameLabAuthorization::elevated() || startupProbe) {
        // 已授权入口不能通过当前用户的 Qt/.NET 插件环境变量加载目录外的代码。
        for (const auto* name : {"QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QT_QPA_GENERIC_PLUGINS",
                 "QT_QPA_PLATFORM", "QT_STYLE_OVERRIDE", "QML_IMPORT_PATH", "QML2_IMPORT_PATH",
                 "QT_QUICK_CONTROLS_CONF", "DOTNET_STARTUP_HOOKS", "DOTNET_ADDITIONAL_DEPS",
                 "DOTNET_SHARED_STORE", "CORECLR_ENABLE_PROFILING", "CORECLR_PROFILER_PATH",
                 "COR_ENABLE_PROFILING", "COR_PROFILER_PATH"}) qunsetenv(name);
        qputenv("QML_DISABLE_DISK_CACHE", "1");
    }
#endif
    // 在创建任一 Quick 窗口前选择线程化呈现；Qt 自行适配当前显示器的 VSync。
    if (!qEnvironmentVariableIsSet("QSG_RENDER_LOOP")) qputenv("QSG_RENDER_LOOP", "threaded");
#ifdef Q_OS_WIN
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
    QApplication a(argc, argv);
    a.setApplicationName("QtRealtimePerformanceMonitor");
    a.setApplicationVersion(BenchmarkFormat::ClientVersion);
#ifdef Q_OS_WIN
    // 正式包首次通过 Windows UAC 安装固定版本；后续由已授权任务启动。
    // 开发/自动化测试目录没有发布清单，不触发授权。取消后仍可普通权限使用。
    const QString permissionHost = a.applicationDirPath() + "/FrameLabPermissionHost.exe";
    if (!startupProbe && !FrameLabAuthorization::elevated()
        && QFileInfo::exists(a.applicationDirPath() + "/manifest.json") && QFileInfo::exists(permissionHost)) {
        if (a.arguments().contains("--frame-lab-authorized")) return 5; // 系统未提供预期令牌时阻止重启循环。
        QProcess authorization;
        authorization.start(permissionHost, {"--launch"});
        if (authorization.waitForStarted(5000) && authorization.waitForFinished(-1)
            && authorization.exitStatus() == QProcess::NormalExit && authorization.exitCode() == 0) return 0;
    }
#endif
    FrameLabDiagnostics::event("startup");
    // 应用级图标会传给任务栏及没有单独指定图标的窗口。
    a.setWindowIcon(FrameLab::appIcon());
    QTemporaryDir probeDirectory;
    QuickWorkspaceWindow w(startupProbe ? probeDirectory.filePath("history") : QString());
    if (startupProbe || w.status() == QQuickView::Error) {
        QJsonArray errors;
        for (const auto& error : w.errors()) errors.append(error.toString());
        const QByteArray diagnosis = QJsonDocument(QJsonObject{{"ready", w.status() == QQuickView::Ready}, {"errors", errors}}).toJson();
        QFile output;
        bool opened = false;
        if (startupProbe) opened = output.open(stdout, QIODevice::WriteOnly);
        else { output.setFileName(QFileInfo(FrameLabDiagnostics::path()).absolutePath() + "/startup-error.json"); opened = output.open(QIODevice::WriteOnly); }
        if (opened) output.write(diagnosis);
        return w.status() == QQuickView::Ready ? 0 : 1;
    }
    // 只有显式诊断参数才保存当前监测状态；不写原始帧，也不影响正常启动。
    QString monitoringDiagnosticsPath;
    for (const auto& argument : a.arguments()) {
        const QString prefix = QStringLiteral("--monitoring-diagnostics=");
        if (argument.startsWith(prefix)) monitoringDiagnosticsPath = argument.mid(prefix.size());
    }
    QTimer monitoringDiagnostics;
    if (!monitoringDiagnosticsPath.isEmpty()) {
        QObject::connect(&monitoringDiagnostics, &QTimer::timeout, &w, [&] {
            auto* business = w.businessController();
            auto* overlay = business->findChild<OverlayController*>();
            if (!overlay) return;
            const auto target = overlay->detection();
            QJsonObject state{{"time", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
                {"pid", static_cast<qint64>(target.processId)},
                {"frameFresh", overlay->frameDataFresh()}, {"output", overlay->outputStatusText()},
                {"playerState", business->playerState()}, {"playerBusy", business->playerBusy()},
                {"playerTarget", business->playerTarget()},
                {"rtss", overlay->rtssStatusText()},
                {"mode", static_cast<int>(overlay->settings().outputMode)}};
            for (const auto& name : {"overlayMonitoringStatus", "captureHintLabel"}) {
                if (auto* label = business->findChild<QLabel*>(name)) {
                    state.insert(name, label->text());
                    state.insert(QString::fromLatin1(name) + "Detail", label->toolTip());
                }
            }
            QJsonArray metrics;
            for (const auto& item : overlay->previewItems())
                metrics.append(QJsonObject{{"id", item.id}, {"value", item.value}, {"available", item.available}});
            state.insert("metrics", metrics);
            QSaveFile file(monitoringDiagnosticsPath);
            if (file.open(QIODevice::WriteOnly)) {
                file.write(QJsonDocument(state).toJson());
                file.commit();
            }
        });
        monitoringDiagnostics.start(1000);
    }
    w.show();
    const int code=a.exec();
    FrameLabDiagnostics::event("presentation",w.frameStatistics());
    FrameLabDiagnostics::event("shutdown");
    return code;
}
