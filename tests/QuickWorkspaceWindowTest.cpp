#include "ui/QuickWorkspaceWindow.h"
#include "ui/AppSettings.h"
#include <QSystemTrayIcon>
#include "ui/QuickHomePage.h"
#include "ui/ApplicationShell.h"
#include "mainwindow.h"
#include "ui/QuickBusinessBridge.h"
#include "ui/BenchmarkEnvironmentWidget.h"
#include "ui/PlayerExperience.h"
#include "core/MySqlHistoryWorker.h"
#include "core/BenchmarkHistoryStore.h"
#include "overlay/OverlayController.h"
#include "overlay/RtssSharedMemoryClient.h"
#include <QStandardPaths>
#include <QUuid>
#include "ui/SecondaryDialogStyle.h"
#include "ui/WindowIcon.h"
#include <QDialogButtonBox>
#include <QPushButton>
#include <QLineEdit>
#include <QComboBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QListWidget>
#include <QTableWidget>
#include <QQmlError>
#include "ui/FrameTimeChartWidget.h"
#include <QApplication>
#include <QQuickItem>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScreen>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QProcess>
#include <QThread>
#include <QStatusBar>
#include <QLabel>
#include <QSGRendererInterface>
#include <QTimer>
#include <QEventLoop>
#include <QDir>
#include <QFile>
#include <QSemaphore>
#include <atomic>
#include <thread>
#include <chrono>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQmlContext>
#include <iostream>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

static void pump(int ms)
{
    // 正常事件循环让场景图按 VSync 唤醒；msleep(1) 在 Windows 可能睡约15ms，
    // 不能用测试程序自身的粗粒度轮询把 300Hz 呈现人为限制到约60Hz。
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
static QQuickItem* visual(QQuickItem* item, const QString& name)
{
    if (!item) return nullptr;
    if (item->objectName() == name) return item;
    for (auto* child : item->childItems()) if (auto* found = visual(child, name)) return found;
    return nullptr;
}
#include "ReportDiagnosticsProbe.h"
int main(int argc, char** argv)
{
    QStringList qmlProblems;
    static QStringList* warningSink = nullptr;
    warningSink = &qmlProblems;
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
        if (type == QtWarningMsg || type == QtCriticalMsg) {
            std::cout << "QT_WARNING " << message.toStdString() << std::endl;
            if (message.contains("qrc:/ui/qml") || message.contains("ReferenceError") || message.contains("TypeError")
                || message.contains("Graphics device lost") || message.contains("Device loss detected")
                || message.contains("Failed to create buffer")) warningSink->append(message);
        }
    });
    qputenv("QSG_RENDER_LOOP", "threaded");
#ifdef Q_OS_WIN
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
    QApplication app(argc, argv);
    if(app.arguments().contains("--report-diagnostics-preview"))QStandardPaths::setTestModeEnabled(true);
    app.setQuitOnLastWindowClosed(false);
    if (app.arguments().contains("--default-black-floor"))
        qputenv("FRAME_LAB_TEST_DEFAULT_SWAPCHAIN_FLOOR", "1");
    QTemporaryDir temporary;
    int failures = 0;
    auto check = [&](bool ok, const char* label) {
        std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
        failures += !ok;
    };
    QuickWorkspaceWindow window(temporary.filePath("history"));
    check(window.status() == QQuickView::Ready, "unified workspace QML loads");
    if (!window.rootObject()) {
        for (const auto& error : window.errors()) std::cout << error.toString().toStdString() << std::endl;
        return 1;
    }
    window.show(); pump(500);
    if(app.arguments().contains("--report-diagnostics-preview"))return reportDiagnosticsProbe(window,qmlProblems);
    {
        auto* entry = visual(window.rootObject(), "quickNav_6");
        auto* page = visual(window.rootObject(), "workspaceRtssLimitContent");
        check(entry && page && !page->isVisible(), "RTSS has its own sidebar entry and initially hidden page");
        if (entry && page) {
            QMetaObject::invokeMethod(entry, "clicked");
            pump(310);
            auto* input = visual(page, "quickRtssLimitInput");
            auto* add = visual(page, "quickRtssAddPanel");
            auto* list = visual(page, "quickRtssGameList");
            auto* modes = visual(add, "quickRtssLimiterMode");
            auto* globalLimit = visual(add, "quickRtssGlobalLimit");
            auto* guide = visual(add, "quickRtssLimiterGuide");
            check(window.currentPage() == 6 && page->isVisible() && input && add && list
                  && add->x() + add->width() < list->x(),
                  "RTSS sidebar opens a left add form and a right game list");
            check(modes && modes->property("count").toInt() == 4, "RTSS offers four limiter modes");
            check(input && modes && modes->parentItem()->y() > input->parentItem()->y(),
                  "RTSS puts the limiter mode below the FPS field");
            check(globalLimit && guide && guide->parentItem() == globalLimit->parentItem()
                  && guide->property("title").toString() == QStringLiteral("限帧模式说明"),
                  "RTSS puts its limiter mode guide in a separate card in the left column");
            auto* gameScroll = visual(list, "quickRtssGameListScroll");
            auto* gameScrollBar = visual(gameScroll, "quickRtssGameListScrollBar");
            check(list && gameScroll && gameScrollBar
                  && qAbs(gameScrollBar->x() + gameScrollBar->width() - gameScroll->width()) < 1.0
                  && qAbs(list->mapToItem(page, QPointF(0, list->height())).y() - (page->height() - 28)) < 1.0,
                  "the RTSS game list fills the page height and owns its scrollbar");
            check(!window.saveRtssFrameLimit("", "-30").value("ok").toBool()
                  && !window.saveRtssFrameLimit("", "59.9405").value("ok").toBool(),
                  "invalid frame limits are rejected before touching RTSS settings");
            check(!window.removeRtssFrameLimit("").value("ok").toBool(),
                  "the game deletion action cannot remove the global cap");

            const QString fixture = qEnvironmentVariable("FRAME_LAB_RTSS_LIMIT_FIXTURE");
            if (!fixture.isEmpty()) {
                const QString name = QFileInfo(fixture).fileName();
                const RtssSharedMemoryClient client;
                if (!QFileInfo(fixture).isFile() || !name.startsWith("FrameLabRtssVerify") || !name.endsWith(".exe")
                    || window.readRtssFrameLimit(name).value("applicationProfile").toBool()) {
                    check(false, "isolated RTSS test executable and unused profile name are required");
                    return 1;
                }
                const auto globalBefore = window.readRtssFrameLimit("");
                check(globalBefore.value("available").toBool(), "RTSS global limit can be read");
                const QString profilePath = QDir(client.installationDirectory()).filePath("Profiles/" + name + ".cfg");
                const auto profileBytes = [&] {
                    QFile file(profilePath);
                    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
                };
                const auto apply = [&](const QString& fps, int mode = -1) {
                    QMetaObject::invokeMethod(page, "beginGame", Q_ARG(QVariant, name));
                    if (mode >= 0 && modes) QMetaObject::invokeMethod(modes, "activated", Q_ARG(int, mode));
                    page->setProperty("draft", fps);
                    QMetaObject::invokeMethod(page, "applyLimit");
                    pump(150);
                    return window.readRtssFrameLimit(name).value("fps").toString() == fps
                        && page->property("messageOk").toBool();
                };
                const auto rtssApplications = client.applications();
                if (qEnvironmentVariableIsSet("FRAME_LAB_RTSS_TEST_GLOBAL") && globalBefore.value("unlimited").toBool()
                    && std::none_of(rtssApplications.cbegin(), rtssApplications.cend(), [](const auto& application) {
                        return application.processId != QCoreApplication::applicationPid();
                    })) {
                    const auto applyGlobal = [&](const QString& fps) {
                        page->setProperty("globalDraft", fps);
                        QMetaObject::invokeMethod(page, "applyGlobal");
                        return window.readRtssFrameLimit("").value("fps").toString() == fps
                            && page->property("globalMessageOk").toBool();
                    };
                    check(applyGlobal("240"), "Chinese page saves and reads the global cap");
                    check(applyGlobal("0"), "global cap is restored to unlimited before launching the fixture");
                    if (window.readRtssFrameLimit("") != globalBefore) return 1;
                }
                const QString rowName = "quickRtssGame_" + name;
                QMetaObject::invokeMethod(page, "beginGame", Q_ARG(QVariant, name));
                check(!visual(list, rowName) && !window.readRtssFrameLimit(name).value("applicationProfile").toBool(),
                      "choosing a program alone does not add a row or create an RTSS profile");
                check(!window.saveRtssFrameLimit(name, "59.94", 4).value("ok").toBool()
                      && !QFileInfo::exists(profilePath), "an unknown limiter mode cannot create a game profile");
                check(apply("59.94"), "adding a program saves its fractional game cap");
                auto* cap = visual(visual(list, rowName), "quickRtssGameFps");
                check(cap && cap->property("text").toString() == "59.94 FPS"
                      && page->property("selectedProcess").toString().isEmpty(),
                      "successful addition clears the form and displays the saved cap on the right");
                const auto count = window.rtssFrameLimitProfiles().size();
                QMetaObject::invokeMethod(page, "beginGame", Q_ARG(QVariant, name.toUpper()));
                check(page->property("editing").toBool() && page->property("selectedProcess").toString() == name
                      && page->property("draft").toString() == "59.94" && window.rtssFrameLimitProfiles().size() == count,
                      "choosing an existing game switches to editing without creating a duplicate");
                if (globalBefore.value("modeSupported").toBool()) {
                    const QStringList modeNames{"Async", "Front Edge Sync", "Back Edge Sync", "NVIDIA Reflex"};
                    for (const int mode : {1, 2, 3, 0}) {
                        const bool saved = apply("59.94", mode);
                        QMetaObject::invokeMethod(page, "beginGame", Q_ARG(QVariant, name));
                        const QByteArray setting = "\nSyncLimiter=" + QByteArray::number(mode);
                        const auto bytes = profileBytes();
                        const auto* listedMode = visual(visual(list, rowName), "quickRtssGameMode");
                        check(saved && modes && modes->property("currentIndex").toInt() == mode
                              && window.readRtssFrameLimit(name).value("mode").toInt() == mode
                              && listedMode && listedMode->property("text").toString() == modeNames.at(mode)
                              && (bytes.contains(setting + "\r\n") || bytes.contains(setting + '\n')),
                              qPrintable(QString("RTSS limiter mode %1 saves and reloads in the list and picker").arg(mode)));
                    }
                    check(!window.saveRtssFrameLimit("", "90", 3).value("ok").toBool()
                          && window.readRtssFrameLimit("") == globalBefore, "game limiter modes leave the RTSS global profile unchanged");
                }
                check(apply("0") && window.readRtssFrameLimit(name).value("unlimited").toBool(),
                      "zero disables the game cap");
                cap = visual(visual(list, rowName), "quickRtssGameFps");
                check(cap && cap->property("text").toString() == "不限帧" && window.rtssFrameLimitProfiles().size() == count,
                      "editing updates the same row with unlimited status");
                auto measure = [&] {
                    QProcess game;
                    game.start(fixture, {"--fps", "60", "--seconds", "9"});
                    if (!game.waitForStarted(3000)) return 0.0;
                    QVector<double> observations;
                    QElapsedTimer elapsed;
                    elapsed.start();
                    bool refreshedIcon = false;
                    while (game.state() != QProcess::NotRunning && elapsed.elapsed() < 12000) {
                        pump(400);
                        if (elapsed.elapsed() < 3000) continue;
                        if (!refreshedIcon) {
                            QMetaObject::invokeMethod(page, "refreshGames");
                            refreshedIcon = true;
                        }
                        for (const auto& application : client.applications()) {
                            if (application.processId != game.processId()) continue;
                            const auto sampleMs = application.sampleEndMs - application.sampleStartMs;
                            if (sampleMs && application.sampleFrames)
                                observations.append(1000.0 * application.sampleFrames / sampleMs);
                        }
                    }
                    if (game.state() != QProcess::NotRunning) { game.terminate(); game.waitForFinished(1500); }
                    if (observations.isEmpty()) return 0.0;
                    std::sort(observations.begin(), observations.end());
                    return observations[observations.size()/2];
                };
                const double uncapped = measure();
                check(apply("30"), "Chinese page replaces the game cap with 30 FPS");
                const double capped = measure();
                std::cout << "RTSS uncapped=" << uncapped << " capped=" << capped << std::endl;
                check(uncapped > 40 && capped >= 28 && capped <= 32, "RTSS applies the configured cap to real OpenGL frames");
                QMetaObject::invokeMethod(page, "refreshGames");
                pump(220);
                auto* row = visual(list, rowName);
                auto* icon = visual(row, "quickRtssGameIcon");
                auto* remove = visual(row, "quickRtssDeleteGame");
                check(icon && icon->property("status").toInt() == 1
                      && QFileInfo(icon->property("source").toUrl().toLocalFile()).isFile(),
                      "game icon is shown from the local cache after the executable closes");
                check(remove && remove->property("danger").toBool(), "the game row has a red delete action");
                const QString captures = qEnvironmentVariable("FRAME_LAB_RTSS_LIMIT_CAPTURE_DIR");
                if (!captures.isEmpty()) {
                    QDir().mkpath(captures);
                    check(window.grabWindow().save(QDir(captures).filePath("rtss-frame-limit.png")),
                          "game icon and red delete action captured");
                }
                QString expectedProfile = QString::fromLatin1(profileBytes());
                const QString originalProfile = expectedProfile;
                expectedProfile.remove(QRegularExpression(
                    QStringLiteral(R"(^(?:Limit|LimitDenominator|LimitTime|LimitTimeDenominator)=[^\r\n]*(?:\r?\n|$))"),
                    QRegularExpression::MultilineOption));
                QMetaObject::invokeMethod(page, "beginGame", Q_ARG(QVariant, name));
                if (remove) QMetaObject::invokeMethod(remove, "clicked");
                pump(180);
                check(!visual(list, rowName) && page->property("selectedProcess").toString().isEmpty(),
                      "deleting a game removes its row and clears an open edit");
                check(!expectedProfile.isEmpty() && expectedProfile != originalProfile
                      && profileBytes() == expectedProfile.toLatin1(),
                      "delete clears only frame limit keys and preserves all other RTSS settings byte for byte");
                check(window.readRtssFrameLimit(name).value("fps") == globalBefore.value("fps"),
                      "the deleted game reads the global limit again");
                check(window.readRtssFrameLimit("") == globalBefore, "game cap leaves the global RTSS configuration unchanged");
                check(qmlProblems.isEmpty(), "RTSS settings flow completes without QML errors");
                window.quitApplication();
                pump(140);
                return failures ? 1 : 0;
            }
            window.navigate(0);
            pump(300);
        }
    }
    {
        // 直接验证真实页面的按钮，不为动画单独创建脱离业务场景的控件。
        window.navigate(1); pump(300);
        auto* button = visual(window.rootObject(), "quickChooseTestGame");
        if (button) {
            const QPointF originalPosition = button->position();
            const qreal originalWidth = button->width();
            button->setProperty("down", true);
            check(button->property("pressOffset").toReal() < 1, "button press starts a transition instead of jumping");
            pump(150);
            check(qAbs(button->property("pressOffset").toReal()-1) < .01 && button->position()==originalPosition
                  && button->width()==originalWidth, "button press moves only its visual content and preserves its hit area");
            button->setProperty("down", false); pump(150);
            check(qAbs(button->property("pressOffset").toReal()) < .01, "button release returns to its original visual position");
            const bool wasEnabled = button->isEnabled();
            button->setEnabled(false); button->setProperty("down", true);
            pump(150);
            check(!button->isEnabled() && qAbs(button->property("pressOffset").toReal()) < .01,
                  "disabled button never retains a pressed offset");
            button->setProperty("down", false); button->setEnabled(wasEnabled);
        } else check(false, "shared action button loads");
        window.navigate(0); pump(300);
    }
    {
        QQmlComponent hardwareComponent(window.engine(),QUrl("qrc:/ui/qml/HardwareTrendPlots.qml"));
        std::unique_ptr<QObject> hardwareView(hardwareComponent.create());
        auto makePlots=[](double value) {
            QVariantList rows;
            for(const QString id:{QString("GPU0"),QString("GPU1")})
                rows.append(QVariantMap{{"id",id},{"display",id},{"available",true},
                    {"curve",QVariantMap{{"points",QVariantList{QVariantMap{{"x",0},{"y",value}}}},
                        {"left",0},{"right",1},{"upper",110.0000000001},{"unit","%"}}}});
            return QVariantList{QVariantMap{{"group","gpuLoad"},{"title","GPU"},{"series",rows}}};
        };
        if(hardwareView)hardwareView->setProperty("plots",makePlots(25));
        pump(25);
        auto* hardwareItem=qobject_cast<QQuickItem*>(hardwareView.get());
        if(hardwareItem)hardwareItem->setWidth(1100);
        pump(25);
        auto* hardwareCard=visual(hardwareItem,"hardwareTrendCard_gpuLoad");
        check(hardwareItem && hardwareItem->property("columns").toInt()==2 && hardwareCard
              && hardwareCard->width()>0 && hardwareCard->width()<hardwareItem->width(),
              "hardware curves use two columns on a wide page");
        if(hardwareItem)hardwareItem->setWidth(640);
        pump(25);
        check(hardwareItem && hardwareItem->property("columns").toInt()==1 && hardwareCard
              && qAbs(hardwareCard->width()-640)<1,
              "hardware curves use the full width on a narrow page");
        QPointer<QQuickItem> selector=hardwareItem ? visual(hardwareItem,"hardwareCurveSelector_gpuLoad") : nullptr;
        auto preferredPlots=makePlots(50);auto preferredPlot=preferredPlots[0].toMap();preferredPlot["preferredId"]="GPU1";preferredPlots[0]=preferredPlot;
        if(hardwareView)hardwareView->setProperty("plots",preferredPlots);
        pump(25);
        check(selector && selector->property("currentIndex").toInt()==1,
              "hardware default selects the GPU saved in the report instead of the first integrated adapter");
        if(selector){selector->setProperty("currentIndex",0);QMetaObject::invokeMethod(selector,"activated",Q_ARG(int,0));}
        if(hardwareView)hardwareView->setProperty("plots",preferredPlots);
        pump(25);
        check(selector && selector->property("currentIndex").toInt()==0,
              "an explicit hardware device choice takes priority over the report default");
        if(selector){selector->setProperty("currentIndex",1);QMetaObject::invokeMethod(selector,"activated",Q_ARG(int,1));}
        if(hardwareView)hardwareView->setProperty("plots",makePlots(75));
        pump(25);
        if(selector)std::cout<<"HARDWARE_SELECTOR count="<<selector->property("count").toInt()
            <<" current="<<selector->property("currentIndex").toInt()<<std::endl;
        check(selector && selector==visual(hardwareItem,"hardwareCurveSelector_gpuLoad")
              && selector->property("currentIndex").toInt()==1,
              "hardware sample refresh preserves the device selector and user selection");
        auto* reading=visual(hardwareItem,"hardwareTrendValue_gpuLoad");
        check(reading && reading->property("text").toString().contains("75"),
              "hardware card displays the selected sensor latest sample");
        auto* percentagePlot=visual(hardwareCard,"quickFramePlot");
        check(percentagePlot && percentagePlot->property("axisUpper").toDouble()==100,
              "percentage chart stays on a 0 to 100 scale despite floating point padding");
    }
    if (app.arguments().contains("--navigation-profile")) {
        // 单独测切页，不把截图读回、硬件启动探测或整套测试混入耗时。
        window.navigate(2); pump(2500);
        auto* metrics = visual(window.rootObject(), "quickOverlayMetrics");
        auto* font = visual(window.rootObject(), "quick_overlayFontCombo");
        QQmlComponent counter(window.engine());
        counter.setData("import QtQuick\nConnections { target: null; property int changes: 0; function onModelChanged() { changes++ } }", QUrl());
        std::unique_ptr<QObject> metricCounter(counter.create()), fontCounter(counter.create());
        if (metricCounter) metricCounter->setProperty("target", QVariant::fromValue(metrics));
        if (fontCounter) fontCounter->setProperty("target", QVariant::fromValue(font));
        QVector<qreal> costs;
        qreal largestHeartbeat = 0;
        QElapsedTimer heartbeatClock; heartbeatClock.start();
        QTimer heartbeat;
        heartbeat.setTimerType(Qt::PreciseTimer); heartbeat.setInterval(5);
        QObject::connect(&heartbeat, &QTimer::timeout, &window, [&] {
            largestHeartbeat = qMax(largestHeartbeat, heartbeatClock.nsecsElapsed() / 1000000.0);
            heartbeatClock.restart();
        });
        heartbeat.start();
        for (int i = 0; i < 80; ++i) {
            QElapsedTimer clock; clock.start();
            window.navigate(i % 4);
            costs.append(clock.nsecsElapsed() / 1000000.0);
            pump(35);
        }
        heartbeat.stop();
        std::sort(costs.begin(), costs.end());
        std::cout << "NAV_PROFILE samples=" << costs.size() << " sync_p50_ms=" << costs[costs.size()/2]
                  << " sync_p95_ms=" << costs[costs.size()*95/100] << " sync_max_ms=" << costs.last()
                  << " heartbeat_max_ms=" << largestHeartbeat
                  << " metrics_resets=" << (metricCounter ? metricCounter->property("changes").toInt() : -1)
                  << " font_resets=" << (fontCounter ? fontCounter->property("changes").toInt() : -1) << std::endl;
        window.close(); pump(200);
        return qmlProblems.isEmpty() ? 0 : 1;
    }
    if (app.arguments().contains("--hold-resize-gap")) {
        // 因果对照：保留已提交的旧帧并扩大真实窗口，刻意放大“窗口先变大”时段。
        // 只存在于独立测试目标，不是正式程序的停帧/冻结功能。
        window.setTitle(app.arguments().contains("--default-black-floor")
            ? "Frame Lab - DXGI floor probe (baseline)" : "Frame Lab - DXGI floor probe (theme)");
        window.resize(1080, 800); window.setPosition(QPoint(20, 20)); pump(300);
        std::atomic_bool armed{false};
        QSemaphore resume;
        auto connection = QObject::connect(&window, &QQuickWindow::afterFrameEnd, &window, [&] {
            if (!armed.exchange(false)) return;
            QMetaObject::invokeMethod(&window, [&] {
                window.resize(1450, 1000);
                std::cout << "GAP_PROBE native window expanded while old frame is held" << std::endl;
            }, Qt::QueuedConnection);
            resume.acquire();
        }, Qt::DirectConnection);
        std::thread release([&] {
            std::this_thread::sleep_for(std::chrono::seconds(35));
            resume.release();
        });
        QTimer::singleShot(500, &window, [&] { armed = true; window.update(); });
        QTimer::singleShot(38000, &app, &QCoreApplication::quit);
        const int result = app.exec();
        release.join();
        QObject::disconnect(connection);
        return result;
    }
    check(!window.businessController()->isVisible(), "hidden business controller is not a second visible shell");
    check(!window.businessController()->statusBar()->isVisible(), "no permanent bottom status line");
    check(!window.businessController()->workspaceHome()->quickView(), "home does not create a nested native Quick window");
    auto* surface = visual(window.rootObject(), "quickWorkspaceSurface");
    auto* home = visual(window.rootObject(), "workspaceHomeContent");
    check(surface && home && home->parentItem() == surface, "home is directly on the rounded work surface");
    {
        // 临时五款游戏只进入当前 QML 视图，不写用户历史，覆盖完整一圈及后台暂停。
        const QVariant originalSnapshot = home->property("homeSnapshot");
        auto* snapshot = originalSnapshot.value<QObject*>();
        QVariantMap fixture;
        for (const char* key : {"hardwareRows", "testCount", "gameCount"})
            fixture[key] = snapshot ? snapshot->property(key) : QVariant();
        QVariantList games;
        for (const QString& name : {QString("Counter-Strike 2"), QString("Cyberpunk 2077"),
                                   QString("Forza Horizon 5"), QString("DOTA 2"), QString("Black Myth")})
            games.append(QVariantMap{{"name", name}, {"iconUrl", ""}, {"fps", 144}, {"when", "轨道测试"}});
        fixture["gameRows"] = games;
        home->setProperty("homeSnapshot", fixture); pump(100);
        auto* space = visual(home, "homeGameSpace");
        auto* game = visual(home, "homeOrbitGame0");
        auto* clock = home->findChild<QObject*>("homeOrbitAnimation");
        check(space && game && clock, "five game orbit scene loads");
        if (space && game && clock) {
            const auto position = game->position();
            const qreal phase = space->property("orbitPhase").toReal();
            pump(450);
            check(space->property("orbitPhase").toReal() > phase
                  && qAbs(game->x()-position.x())>.2 && qAbs(game->y()-position.y())>.2,
                  "slow orbit moves games on both axes around the central sphere");
            window.navigate(1); pump(70);
            const qreal hiddenPhase = space->property("orbitPhase").toReal();
            pump(120);
            check(clock->property("paused").toBool()
                  && qAbs(space->property("orbitPhase").toReal()-hiddenPhase)<.00001,
                  "orbit pauses on a hidden home page");
            window.navigate(0); pump(100);
            check(space->property("orbitPhase").toReal()>hiddenPhase,
                  "returning home resumes orbit without restarting its phase");
            window.showMinimized(); pump(100);
            const qreal minimizedPhase = space->property("orbitPhase").toReal();
            pump(120);
            check(clock->property("paused").toBool()
                  && qAbs(space->property("orbitPhase").toReal()-minimizedPhase)<.00001,
                  "minimized window pauses game orbit");
            window.showNormal(); pump(150);
            check(!clock->property("paused").toBool()
                  && space->property("orbitPhase").toReal()>minimizedPhase,
                  "restoring the window resumes game orbit");
            clock->setProperty("paused", true);
            bool bounds = true;
            for (const QSize size : {QSize(1080,800), QSize(1280,840), QSize(1600,1000)}) {
                window.resize(size); pump(30);
                for (int step=0; step<24; ++step) {
                    space->setProperty("orbitPhase", step*6.283185307179586/24);
                    for (int i=0; i<5; ++i) {
                        auto* item=visual(home,"homeOrbitGame"+QString::number(i));
                        bounds &= item && item->x()>=0 && item->x()+item->width()<=space->width()
                            && item->y()>=94 && item->y()+item->height()<=space->height()-112
                            && item->rotation()==0 && item->scale()==1;
                    }
                }
            }
            check(bounds, "all games remain upright inside the orbit area for a full revolution at three window sizes");
            window.resize(1280,840); space->setProperty("orbitPhase",0); pump(50);
            const QString captures=qEnvironmentVariable("FRAME_LAB_ORBIT_CAPTURE_DIR");
            if (!captures.isEmpty()) {
                check(window.grabWindow().save(QDir(captures).filePath("orbit-start.png")), "initial orbit screenshot saved");
                space->setProperty("orbitPhase",1.570796326794897); pump(50);
                check(window.grabWindow().save(QDir(captures).filePath("orbit-quarter.png")), "quarter revolution screenshot saved");
            }
        }
        home->setProperty("homeSnapshot",originalSnapshot);
        // 恢复绑定，后续真实历史刷新仍沿用可见性暂停规则。
        if (clock) {
            QQmlExpression restore(qmlContext(clock), clock,
                "paused = Qt.binding(function() { return running && (gameSpace.orbitCount === 0 || !gameSpace.orbitActive); })");
            restore.evaluate();
            check(!restore.hasError(), "orbit visibility binding restored after geometry fixture");
        }
        window.resize(1280,840); pump(30);
    }
    {
        auto* rail = visual(window.rootObject(), "quickIconRail");
        auto* toggle = visual(window.rootObject(), "quickSidebarToggle");
        // 可选截图只用于本次视觉核对；正常回归不读回 GPU，不改变动画的计时。
        const QString captures = qEnvironmentVariable("FRAME_LAB_SIDEBAR_CAPTURE_DIR");
        auto capture = [&](const QString& name) {
            if (!captures.isEmpty()) check(window.grabWindow().save(QDir(captures).filePath(name)),
                                           "sidebar visual evidence saved");
        };
        auto toggleSidebar = [&] {
            if (toggle) QMetaObject::invokeMethod(toggle, "triggered");
        };
        check(rail && toggle && surface && qAbs(surface->x()-88)<0.1,
              "sidebar starts expanded without an entry animation");
        if (rail && toggle && surface) {
            capture("expanded.png");
            toggleSidebar();
            check(rail->isVisible() && !rail->isEnabled() && surface->x()>12,
                  "collapse keeps the rail rendered while disabling its navigation input");
            bool closingFrame = false;
            QElapsedTimer wait; wait.start();
            while (wait.elapsed()<180 && !closingFrame) {
                pump(16);
                closingFrame = rail->opacity()>0 && rail->opacity()<1
                    && surface->x()>12 && surface->x()<88 && rail->x()<8;
            }
            check(closingFrame, "collapse renders a sliding fading intermediate frame");
            capture("collapsing.png");
            pump(300);
            check(!rail->isVisible() && qAbs(surface->x()-12)<0.1,
                  "collapse finishes hidden and gives its space to the work surface");
            capture("collapsed.png");
            toggleSidebar();
            bool openingFrame = false;
            wait.restart();
            while (wait.elapsed()<180 && !openingFrame) {
                pump(16);
                openingFrame = rail->isVisible() && rail->opacity()>0 && rail->opacity()<1
                    && surface->x()>12 && surface->x()<88;
            }
            check(openingFrame, "expansion renders a sliding fading intermediate frame");
            // 过渡中反向、缩放，再反向展开，检查最终目标及工作面右边距。
            const qreal beforeReverse = surface->x();
            toggleSidebar();
            check(qAbs(surface->x()-beforeReverse)<0.1,
                  "rapid reversal continues at the current position without a jump");
            window.resize(1150, 820); pump(32);
            check(qAbs(surface->x()+surface->width()-(window.width()-16))<0.1,
                  "resizing during a sidebar transition keeps the right edge attached");
            toggleSidebar(); pump(320);
            check(rail->isVisible() && rail->isEnabled() && qAbs(rail->opacity()-1)<0.01
                  && qAbs(surface->x()-88)<0.1 && qAbs(rail->x()-8)<0.1,
                  "rapid toggles settle at the final expanded target");
            check(home == visual(window.rootObject(), "workspaceHomeContent"),
                  "sidebar transitions retain the existing page and its state");
            window.resize(1280, 840); pump(30);
        }
    }
    {
        auto* button = visual(window.rootObject(), "quickNav_2");
        auto* hint = visual(window.rootObject(), "quickNavHint_2");
        auto* otherHint = visual(window.rootObject(), "quickNavHint_4");
        auto* settings = visual(window.rootObject(), "quickNav_4");
        check(button && hint && settings && otherHint, "sidebar hover hints load for navigation and settings");
        if (button && hint && settings && otherHint && surface) {
            window.requestActivate();
            pump(100);
            const auto center = [](QQuickItem* item) {
                return item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
            };
            auto mouse = [&](QEvent::Type type, const QPointF& point, Qt::MouseButton button, Qt::MouseButtons buttons) {
                QMouseEvent event(type, point, window.mapToGlobal(point.toPoint()), button, buttons, Qt::NoModifier);
                QCoreApplication::sendEvent(&window, &event);
            };
            const auto move = [&](const QPointF& point) { mouse(QEvent::MouseMove, point, Qt::NoButton, Qt::NoButton); };
            const QPointF outside = surface->mapToScene(QPointF(240, 150));
            move(outside);
            button->forceActiveFocus();
            pump(440);
            check(button->hasActiveFocus() && !hint->isVisible(), "keyboard focus alone cannot open the sidebar hint");

            move(center(button));
            pump(60);
            check(!hint->isVisible(), "passing over an icon does not open its delayed hint");
            move(outside);
            pump(290);
            check(!hint->isVisible(), "leaving before the delay cancels the pending hint");

            move(center(button));
            QElapsedTimer animation;
            animation.start();
            while (hint->opacity() == 0 && animation.elapsed() < 900) pump(10);
            check(hint->isVisible() && hint->opacity() > 0 && hint->opacity() < 1,
                  "sidebar hint renders an intermediate entrance opacity");
            pump(200);
            check(hint->opacity() == 1 && center(hint).x() > center(button).x(),
                  "rounded sidebar hint settles beside the hovered icon");
            const QString captures = qEnvironmentVariable("FRAME_LAB_SIDEBAR_HINT_CAPTURE_DIR");
            if (!captures.isEmpty()) {
                QDir().mkpath(captures);
                check(window.grabWindow().save(QDir(captures).filePath("sidebar-hint-light.png")),
                      "sidebar light hint screenshot saved");
            }

            mouse(QEvent::MouseButtonPress, center(button), Qt::LeftButton, Qt::LeftButton);
            mouse(QEvent::MouseButtonRelease, center(button), Qt::LeftButton, Qt::NoButton);
            check(window.currentPage() == 2, "clicking the hovered icon switches to game monitoring");
            button->forceActiveFocus();
            move(center(hint));
            animation.restart();
            while (hint->opacity() == 1 && animation.elapsed() < 500) pump(10);
            check(hint->opacity() > 0 && hint->opacity() < 1, "leaving the icon begins the exit animation");
            pump(170);
            check(button->hasActiveFocus() && !hint->isVisible() && hint->opacity() == 0,
                  "after switching pages the hint disappears even when the icon keeps focus");

            const bool dark = window.preferences()->darkMode();
            if (!captures.isEmpty()) window.preferences()->setDarkMode(true);
            move(center(settings));
            pump(485);
            check(otherHint->isVisible() && !hint->isVisible(), "settings shows its own hint without reviving the previous tab");
            if (!captures.isEmpty()) {
                check(window.grabWindow().save(QDir(captures).filePath("sidebar-hint-dark.png")),
                      "sidebar dark hint screenshot saved");
                window.preferences()->setDarkMode(dark);
            }
            move(outside);
            window.navigate(0);
            pump(165);
            check(!otherHint->isVisible(), "leaving settings dismisses the hint on navigation");
            window.rootObject()->forceActiveFocus();
        }
    }
    auto* sheet = window.rootObject()->findChild<QObject*>("quickDetailSheet");
    const auto detailCaptures=qEnvironmentVariable("FRAME_LAB_DETAILS_CAPTURE_DIR");
    if(!detailCaptures.isEmpty())QDir().mkpath(detailCaptures);
    window.businessController()->workspaceHome()->showHardwareDetails(); pump(180);
    check(sheet && sheet->property("visible").toBool()
        && sheet->property("sections").toList().size() >= 7,
        "hardware details opens categorized live Quick sheet without a Widgets dialog");
    check(!window.businessController()->findChild<QDialog*>("hardwareDetailsDialog"), "hardware detail no longer creates legacy text window");
    if(!detailCaptures.isEmpty())window.grabWindow().save(QDir(detailCaptures).filePath("hardware-details.png"));
    if (sheet) QMetaObject::invokeMethod(sheet, "close"); pump(110);
    if(auto* help=visual(window.rootObject(),"quickTitleHelp"))QMetaObject::invokeMethod(help,"triggered");
    pump(170);
    check(sheet && sheet->property("heading").toString() == "显示与呈现"
        && sheet->property("sections").toList().size() >= 6, "top help opens themed diagnostic sheet with measurement and privacy details");
    if(!detailCaptures.isEmpty())window.grabWindow().save(QDir(detailCaptures).filePath("help-details.png"));
    if (sheet) QMetaObject::invokeMethod(sheet, "close"); pump(110);
    {
        QDialog form(window.businessController()); form.setWindowTitle("视觉测试表单");
        auto* layout = new QVBoxLayout(&form);
        auto* password = new QLineEdit(&form); password->setEchoMode(QLineEdit::Password); password->setText("fixture-secret"); layout->addWidget(password);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &form);
        buttons->button(QDialogButtonBox::Ok)->setText("确认上传"); layout->addWidget(buttons);
        form.show(); pump(50);
        check(form.property("secondaryPolished").toBool() && password->echoMode() == QLineEdit::Password
            && password->text() == "fixture-secret" && buttons->button(QDialogButtonBox::Ok)->text() == "确认上传",
            "secondary styling preserves masked fields and explicit action labels");
        const int count = layout->count(); FrameLab::polishSecondaryDialog(&form);
        check(layout->count() == count && form.windowHandle()->transientParent() == &window,
            "secondary theme is idempotent and owns visible workspace");
        form.hide();
    }
    // 校验每个中间几何状态，不只看最终截图；字体不使用位图放大或页面 scale。
    qreal largestMs = 0;
    bool geometryOk = true;
    QImage last;
    QVector<qreal> resizeCosts;
    for (int axis = 0; axis < 3; ++axis) {
        for (int i = 0; i < 40; ++i) {
            const int n = i < 20 ? i : 39 - i;
            QElapsedTimer cost; cost.start();
            window.resize(1080 + (axis != 1 ? n * 5 : 0), 800 + (axis != 0 ? n * 2 : 0));
            QApplication::processEvents();
            geometryOk &= surface->width() == window.width() - 104 && surface->height() == window.height() - 68;
            geometryOk &= home->width() == surface->width() && home->height() == surface->height() && home->scale() == 1;
            largestMs = qMax(largestMs, cost.nsecsElapsed() / 1000000.0);
            resizeCosts.append(cost.nsecsElapsed() / 1000000.0);
            if (resizeCosts.last() > 50)
                std::cout << "RESIZE_SLOW axis=" << axis << " step=" << i << " ms=" << resizeCosts.last() << std::endl;
        }
        pump(100);
    }
    check(geometryOk, "all resize states have synchronized unscaled layout");
    std::cout << "RESIZE_CPU_MAX_MS " << largestMs << std::endl;
    std::sort(resizeCosts.begin(), resizeCosts.end());
    std::cout << "RESIZE_CPU_P50_MS " << resizeCosts[resizeCosts.size()/2]
              << " P95_MS " << resizeCosts[resizeCosts.size()*95/100] << std::endl;
    // GPU 读回截图会改变交换链同步，不能把读回开销混进连续拖边耗时。
    last = window.grabWindow();
    const qreal dpr = last.devicePixelRatio();
    auto* cornerCurve = visual(window.rootObject(), "surfaceCornerCurve");
    check(cornerCurve && cornerCurve->property("rendererType").toInt() == 4,
          "rounded surface uses analytical curve antialiasing");
    int blendedCornerPixels = 0;
    // 深紫工作面与浅白地板之间应有中间覆盖色，而不是二值阶梯。
    const QColor floor=window.color();
    const qreal radius = surface->property("radius").toReal();
    for (int y = 0; y < qRound(radius * dpr); ++y) {
        for (int x = 0; x < qRound(radius * dpr); ++x) {
            const QColor c = last.pixelColor(qRound((surface->x() + surface->width() - radius) * dpr) + x,
                                             qRound(surface->y() * dpr) + y);
            if (c.red() > 50 && c.red() < floor.red() - 4
                && c.green() > 45 && c.green() < floor.green() - 4)
                ++blendedCornerPixels;
        }
    }
    const QString cornerEvidence=qEnvironmentVariable("FRAME_LAB_SETTINGS_CAPTURE_DIR");
    if(!cornerEvidence.isEmpty()) last.save(QDir(cornerEvidence).filePath("corner-regression.png"));
    std::cout<<"CORNER blended="<<blendedCornerPixels<<" dpr="<<dpr<<" expected="<<floor.name().toStdString()
             <<" pixel="<<last.pixelColor(qRound((window.width()-5)*dpr),qRound(100*dpr)).name().toStdString()<<'\n';
    check(blendedCornerPixels >= 5, "rounded edge contains fractional pixel coverage");
    check(!last.isNull() && last.pixelColor(qRound((window.width() - 5) * dpr), qRound(100 * dpr))  .rgba() == window.color().rgba(),
          "outer floor remains themed after all resize axes");
    window.resetFrameStatistics();
    window.rootObject()->setProperty("cadenceProbe", true);
    pump(1600);
    window.rootObject()->setProperty("cadenceProbe", false);
    const auto stats = window.frameStatistics();
    std::cout << "DISPLAY " << window.displayName().toStdString() << " Hz=" << window.refreshRate()
        << " API=" << stats.value("graphicsApi").toInt() << " samples=" << stats.value("samples").toInt()
        << " median_ms=" << stats.value("medianMs").toDouble() << " p95_ms=" << stats.value("p95Ms").toDouble() << std::endl;
    check(window.screen() && qAbs(window.refreshRate() - window.screen()->refreshRate()) < .01,
          "refresh rate reads the current screen, not a hardcoded constant");
    check(stats.value("samples").toInt() > 10, "real frameSwapped samples collected");
    check(stats.value("graphicsApi").toInt() == static_cast<int>(QSGRendererInterface::Direct3D11), "actual D3D11 backend verified");
    check(stats.value("resizeFloorReady").toBool()
          && stats.value("resizeFloorArgb").toUInt() == window.color().rgba()
          && stats.value("resizeFloorScaling").toInt() == 1,
          "native DXGI uncovered area uses theme floor without stretching old pixels");
    std::cout << "DXGI_FLOOR scaling=" << stats.value("resizeFloorScaling").toInt()
        << " updates=" << stats.value("resizeFloorUpdates").toInt()
        << " error=" << stats.value("resizeFloorError").toLongLong() << std::endl;
    for (QScreen* screen : app.screens()) {
        window.setScreen(screen);
        window.setPosition(screen->availableGeometry().topLeft() + QPoint(20, 20));
        pump(350);
        check(window.screen() && qAbs(window.refreshRate() - window.screen()->refreshRate()) < .01,
              "screen move updates refresh metadata");
        check(qAbs(window.devicePixelRatio() - window.screen()->devicePixelRatio()) < .01,
              "screen move follows native device pixel ratio");
        std::cout << "SCREEN " << window.displayName().toStdString() << " Hz=" << window.refreshRate()
            << " DPR=" << window.devicePixelRatio() << " logicalDpi=" << window.screen()->logicalDotsPerInch()
            << " geometry=" << window.screen()->geometry().width() << "x" << window.screen()->geometry().height() << std::endl;
    }
    for (int page = 1; page < 3; ++page) {
        window.navigate(page); pump(150);
        bool nativeChild = false;
        for (auto* candidate : QGuiApplication::allWindows()) nativeChild |= candidate->parent() == &window;
        const QStringList names{"workspaceHomeContent", "workspaceGameTestContent", "workspaceOverlayContent"};
        auto* content = visual(window.rootObject(), names[page]);
        check(window.currentPage() == page && !nativeChild && content && content->isVisible()
              && content->parentItem() == surface && !home->isVisible(), "business page renders directly in shared Quick scene without native host");
        bool sync = true;
        for (int axis = 0; axis < 3; ++axis) {
            for (int i = 0; i < 12; ++i) {
                window.resize(1080 + (axis != 1 ? i * 7 : 0), 800 + (axis != 0 ? i * 3 : 0));
                QApplication::processEvents();
                sync &= content->width() == surface->width() && content->height() == surface->height() && content->scale() == 1;
            }
        }
        check(sync, "each business page stays unscaled and synchronized on all resize axes");
    }
    window.goBack(); check(window.currentPage() == 1, "back navigation preserves page history");
    window.goForward(); check(window.currentPage() == 2, "forward navigation preserves page history");
    window.navigate(0); pump(300);
    check(!window.businessHost() && home->isVisible(), "home restores single Quick scene");
    auto* bridge = window.businessBridge();
    auto* veil = visual(window.rootObject(), "quickPageTransitionVeil");
    window.navigate(1); pump(35);
    check(veil && veil->opacity() > 0.15 && veil->opacity() < 0.62,
        "page change starts a visible lightweight transition");
    window.navigate(2); window.navigate(4); window.navigate(0); pump(35);
    check(window.currentPage() == 0 && home->isVisible() && veil && veil->opacity() > 0.15,
        "rapid navigation cancels prior fade and immediately shows final target");
    // Debug和后台游戏争用GPU时，动画首帧可能迟于壁钟计时；按完成态有界等待。
    QElapsedTimer transitionWait; transitionWait.start();
    while(veil && veil->isVisible() && transitionWait.elapsed()<2000) pump(10);
    check(veil && !veil->isVisible() && veil->opacity() == 0 && home->opacity() == 1,
        "transition settles without a leftover mask or page opacity");
    window.resize(1280, 840); pump(30);
    check(!veil->isVisible(), "resize never restarts page transition");
    window.navigate(1); pump(150);
    auto* sourceCombo = window.businessController()->findChild<QComboBox*>("sourceModeCombo");
    auto* sourceField = visual(window.rootObject(), "quick_sourceModeCombo");
    check(sourceCombo->count() == 2 && sourceField && sourceField->isVisible(),
        "explicit development build keeps source tools for isolated simulation tests");
    check(bridge->edit("sourceModeCombo", sourceCombo->findData(1)), "Quick source selection preserves real-capture mode");
    check(!bridge->edit("databasePasswordEdit", "must-not-leak"), "credential controls cannot be accessed from Quick bridge");
    check(bridge->edit("processNameEdit", "QuickBridgeTest.exe")
          && window.businessController()->findChild<QLineEdit*>("processNameEdit")->text() == "QuickBridgeTest.exe", "Quick process input reaches original business control");
    check(!bridge->click("exportCsvButton") && !bridge->click("currentSubmissionButton"), "disabled export is guarded and upload is unavailable");
    auto* quickInput = visual(window.rootObject(), "quick_processNameEdit");
    {
        auto* hint = window.businessController()->findChild<QLabel*>("captureHintLabel");
        const QString oldText = hint->text(), oldTip = hint->toolTip();
        hint->setText("采集错误（悬停查看详情）");
        hint->setToolTip("权限不足：requires elevated privilege\n完整诊断第二行");
        bridge->refresh(); pump(120);
        auto* label = visual(window.rootObject(), "quickPerformanceTestStatus");
        auto* tooltip = label ? label->findChild<QObject*>("quickDiagnosticHint_quickPerformanceTestStatus") : nullptr;
        auto* popup = label ? label->findChild<QObject*>("quickDiagnosticDetails_quickPerformanceTestStatus") : nullptr;
        check(label && label->property("details").toString() == hint->toolTip(),
              "primary performance status carries full capture diagnostic instead of text only");
        if (label) {
            const QPointF point = label->mapToScene(QPointF(12, label->height()/2));
            QMouseEvent move(QEvent::MouseMove, point, point+QPointF(window.position()), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &move); pump(600);
            check(tooltip && tooltip->property("visible").toBool(), "hover opens capture diagnostic tooltip on primary card");
            label->forceActiveFocus();
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &enter); pump(80);
            check(popup && popup->property("visible").toBool(), "keyboard opens selectable full diagnostic details");
            window.grabWindow().save("capture-diagnostic-details.png");
            if (popup) QMetaObject::invokeMethod(popup, "close");
            // Basic Popup关闭动画期间遮罩仍接收输入，不能立刻把下一次点击送给旧遮罩。
            QElapsedTimer popupWait; popupWait.start();
            while (popup && popup->property("visible").toBool() && popupWait.elapsed()<2000) pump(10);
            pump(30);
        }
        hint->setText(oldText); hint->setToolTip(oldTip); bridge->refresh();
    }
    quickInput->forceActiveFocus();
    quickInput->setProperty("text", "Typing-not-yet-committed.exe");
    window.businessController()->findChild<QLabel*>("captureHintLabel")->setText("采样刷新测试");
    bridge->refresh(); pump(180);
    check(quickInput->property("text").toString() == "Typing-not-yet-committed.exe",
          "telemetry refresh never overwrites focused text input");
    QMetaObject::invokeMethod(quickInput, "editingFinished", Qt::DirectConnection);
    check(window.businessController()->findChild<QLineEdit*>("processNameEdit")->text() == "Typing-not-yet-committed.exe",
          "Quick text editingFinished commits through original slots");
    window.rootObject()->forceActiveFocus();
    auto* chart = dynamic_cast<FrameTimeChartWidget*>(window.businessController()->findChild<QChartView*>("frameTimeChartWidget"));
    chart->addFrame({1, 16.7}); chart->addFrame({2, 22}); bridge->refresh();
    check(bridge->data().value("curve").toMap().value("points").toList().size() >= 2, "real-time curve values reach Quick vector plot");
    bridge->edit("sourceModeCombo", sourceCombo->findData(0));
    auto* environment=window.businessController()->findChild<BenchmarkEnvironmentWidget*>();
    auto configurationFixture=environment->snapshot();
    configurationFixture.savedGameSettings={{"MSAA","4×"},{"来源文件","fixture-video.txt"}};
    environment->setSession(configurationFixture);bridge->refresh();
    check(visual(window.rootObject(),"quickGameConfigurationCard")
          && bridge->data().value("gameConfiguration").toMap().value("rows").toList().size()==6,
          "automatic game configuration card receives all six fields");
    check(bridge->click("startBenchmarkButton"), "development test starts recording through the Quick action bridge");
    auto nextConfiguration=configurationFixture;nextConfiguration.savedGameSettings["MSAA"]="8×";
    environment->setSession(nextConfiguration);
    pump(1100);
    check(bridge->click("stopBenchmarkButton"), "development test stops recording through original session builder");
    QElapsedTimer finalization;finalization.start();
    while(!window.businessController()->playerHasResult()&&finalization.elapsed()<5000)pump(5);
    check(window.businessController()->playerResult().savedGameSettings==configurationFixture.savedGameSettings,
          "recorded game settings remain frozen when the editor changes during capture");
    check(window.currentPage()==5,"completed recording opens the dedicated history report page");
    window.navigate(1);
    bridge->refresh();
    check(bridge->data().value("hasResult").toBool()
          && !bridge->data().value("resultAverageFpsValue").toMap().value("text").toString().isEmpty(),
          "completed session metrics appear in the Quick result panel");
    bridge->edit("sourceModeCombo", sourceCombo->findData(1));
    window.navigate(2); pump(150);
    auto* windowsCombo = window.businessController()->findChild<QComboBox*>("overlayRunningWindowsCombo");
    QImage iconFixture(24, 24, QImage::Format_ARGB32); iconFixture.fill(QColor("#8156bf"));
    const QString iconUrl = FrameLab::windowIconUrl(iconFixture);
    windowsCombo->addItem("Icon fixture · Window", "IconFixture.exe");
    windowsCombo->setItemData(windowsCombo->count() - 1, iconUrl, Qt::UserRole + 1);
    bridge->refresh(); pump(30);
    const auto chooser = bridge->data().value("overlayRunningWindowsCombo").toMap();
    check(chooser.value("icons").toStringList().last() == iconUrl && QFileInfo(QUrl(iconUrl).toLocalFile()).exists(),
        "window icons are generated once and forwarded with window options");
    window.navigate(4); pump(100);
    auto* quickCombo = visual(window.rootObject(), "quick_overlayRunningWindowsCombo");
    auto* chooserPopup = quickCombo ? quickCombo->property("popup").value<QObject*>() : nullptr;
    if (chooserPopup) QMetaObject::invokeMethod(chooserPopup, "open"); pump(150);
    check(chooserPopup && chooserPopup->property("visible").toBool(), "rounded window picker loads icon delegates");
    if (chooserPopup) QMetaObject::invokeMethod(chooserPopup, "close"); pump(100);
    windowsCombo->removeItem(windowsCombo->count() - 1); bridge->refresh();
    auto* sizeSpin = window.businessController()->findChild<QSpinBox*>("overlayFontSizeSpin");
    const int previousSize = sizeSpin->value();
    check(bridge->edit("overlayFontSizeSpin", previousSize == 20 ? 21 : 20) && sizeSpin->value() != previousSize, "Quick appearance changes reuse original settings persistence");
    bridge->edit("overlayFontSizeSpin", previousSize);
    auto* metricList = window.businessController()->findChild<QListWidget*>("overlayMetricList");
    const auto metricState = bridge->data().value("metrics").toList();
    check(metricList->count() > 0 && metricState.size() == metricList->count(), "complete dynamic sensor catalog exposed, not a fixed short metric list");
    // 分类依据稳定设备类型，不使用用户可改的别名；二级界面仍操作原始行身份。
    bool metricGroupsOk = true;
    for (const auto& value : bridge->metrics()) {
        const auto entry = value.toMap();
        metricGroupsOk &= !entry.value("group").toString().isEmpty();
        if (entry.value("id").toString().startsWith("frame."))
            metricGroupsOk &= entry.value("group").toString() == QStringLiteral("帧率与帧时间");
    }
    check(metricGroupsOk, "metric categories derive from stable sensor metadata");
    {
        auto* oc=window.businessController()->findChild<OverlayController*>();
        const auto old=oc->settings();
        bridge->checkMetrics({"frame.currentFps","frame.averageFps","nonexistent.sensor"},true);
        check(oc->settings().metricOrder.contains("frame.averageFps") && !oc->settings().metricOrder.contains("nonexistent.sensor"),"bulk selection accepts only valid available IDs");
        const auto ids=oc->settings().metricOrder;
        bridge->applyOverlayStyle(3);
        check(oc->settings().metricOrder==ids && oc->settings().backgroundOpacity==0,"visual preset preserves metrics and supports transparent background");
        check(bridge->setOverlayColor("overlayBackgroundColorButton","#00112233") && oc->settings().backgroundOpacity==0 && oc->settings().backgroundColor.alpha()==255,"background alpha has a single canonical opacity source");
        check(!bridge->setOverlayColor("overlayBackgroundColorButton","not-a-color"),"invalid color is rejected without changing configuration");
        oc->applySettings(old);bridge->refresh();
    }
    window.navigate(4); pump(100);
    auto* overlayContent = visual(window.rootObject(), "workspaceOverlayContent");
    auto* outputChooser=visual(window.rootObject(),"quick_overlayOutputModeCombo");
    const auto outputOptions=bridge->data().value("overlayOutputModeCombo").toMap().value("options").toStringList();
    check(outputChooser && outputChooser->isVisible() && outputOptions.size()==3
          && outputOptions[0].contains("优先 RTSS") && outputOptions[2].contains("全屏兼容"),
          "display channels move to Settings with all original options");
    {
        // 前面的报告场景可留下模态弹层；布局截图只观察当前监测页。
        auto* reportSheet = window.rootObject()->findChild<QObject*>("quickPlayerSheet");
        if (reportSheet) QMetaObject::invokeMethod(reportSheet, "close");
        pump(200);
        auto* target = visual(window.rootObject(), "quickOverlayTargetCard");
        auto* compatibilityCard = visual(window.rootObject(), "quickOverlayCompatibilityCard");
        check(target && target->isVisible() && compatibilityCard && compatibilityCard->isVisible(),
              "identification, compatibility and shortcuts live in Settings");
        window.navigate(2); pump(80);
        check(overlayContent && overlayContent->property("currentTab").toInt()==0
              && !visual(window.rootObject(),"quickOverlayDetailsToggle")
              && !visual(window.rootObject(),"quickOverlayCompatibilityToggle"),
              "monitoring opens overview and removes expansion toggles");
        if(overlayContent) overlayContent->setProperty("currentTab",1); pump(100);
        auto* preview=visual(window.rootObject(),"quickOverlayPreviewColumn");
        auto* editor=visual(window.rootObject(),"quickOverlayEditor");
        auto* appearance=visual(window.rootObject(),"quickOverlayAppearanceCard");
        check(preview && editor && appearance && appearance->isVisible()
              && editor->mapToItem(overlayContent,QPointF()).x() > preview->mapToItem(overlayContent,QPointF()).x()+preview->width(),
              "preview and persistent details sit side by side on second tab");
        const QString captureDir=qEnvironmentVariable("FRAME_LAB_SETTINGS_CAPTURE_DIR");
        if(!captureDir.isEmpty()) check(window.grabWindow().save(QDir(captureDir).filePath("overlay-editor-light.png")),"new overlay editor captured");
    }
    if (overlayContent) QMetaObject::invokeMethod(overlayContent, "openMetricSettings");
    pump(180);
    // Popup的视觉父项是窗口Overlay，不是业务ScrollView，需从窗口contentItem查找。
    auto* metricSearch = visual(window.contentItem(), "metricCategorySearch");
    check(metricSearch && visual(window.contentItem(), "metricCategory_CPU")
        && visual(window.rootObject(), "quickConfigureMetrics"), "categorized secondary settings replace the long primary metric list");
    auto* metricSheet = overlayContent ? overlayContent->findChild<QObject*>("quickMetricSelectionSheet") : nullptr;
    auto* cpuCategory = visual(window.contentItem(), "metricCategory_CPU");
    if (cpuCategory) QMetaObject::invokeMethod(cpuCategory, "clicked");
    pump(60);
    check(metricSheet && metricSheet->property("category").toString() == "CPU", "CPU category button selects its hardware group");
    if (metricSearch) metricSearch->setProperty("text", "NoSensorMatchesThisQuery");
    pump(30);
    QVariant matches;
    if (metricSheet) QMetaObject::invokeMethod(metricSheet, "visibleCount", Q_RETURN_ARG(QVariant, matches));
    check(metricSheet && matches.toInt() == 0, "category-local search handles empty results");
    if (metricSearch) metricSearch->setProperty("text", "");
    if (metricSheet) metricSheet->setProperty("category", QStringLiteral("帧率与帧时间"));
    pump(60);
    // 真实点击分类后的勾选控件，确认过滤列表没有把CPU行序号误当成帧指标序号。
    if (metricList->count() > 0) {
        const auto id = metricList->item(0)->data(Qt::UserRole).toString();
        auto* checkbox = visual(window.contentItem(), "metricCheck_" + id);
        const bool oldValue = metricList->item(0)->checkState() == Qt::Checked;
        if (checkbox) { checkbox->setProperty("checked", !oldValue); QMetaObject::invokeMethod(checkbox, "clicked"); }
        check(checkbox && (metricList->item(0)->checkState() == Qt::Checked) != oldValue,
              "filtered checkbox preserves original metric identity");
        bridge->checkMetric(0, oldValue);
    }
    if (metricSheet) metricSheet->setProperty("category", QStringLiteral("已选项目"));
    check(visual(window.contentItem(),"metricCategorySelectAll") && visual(window.rootObject(),"quickLiveOverlayPreview"),"classification bulk selection and real-value preview are present");
    pump(80);
    window.grabWindow().save("metric-settings-categorized.png");
    if (metricSheet) QMetaObject::invokeMethod(metricSheet,"close");
    {
        auto* oc=window.businessController()->findChild<OverlayController*>();
        const auto old=oc->settings();
        // 每个BusinessField都有同名调色板，不能随意取首个（可能属于隐藏字段）。
        // 展开实际设置并点击背景按钮，等待真实弹窗状态，而不是依赖固定100ms。
        overlayContent->setProperty("currentTab",1);
        pump(30);
        auto* colorButton=visual(window.rootObject(),"quick_overlayBackgroundColorButton");
        QObject* colorSheet=nullptr;
        for(QObject* owner=colorButton; owner && owner!=overlayContent; owner=owner->parent()) {
            colorSheet=owner->findChild<QObject*>("quickOverlayColorSheet",Qt::FindDirectChildrenOnly);
            if(colorSheet) break;
        }
        if(colorButton) QMetaObject::invokeMethod(colorButton,"clicked");
        QElapsedTimer popupWait; popupWait.start();
        while(colorSheet && !colorSheet->property("visible").toBool() && popupWait.elapsed()<1500) pump(10);
        check(colorSheet && colorSheet->property("visible").toBool(),"Chinese color popup opens in the Quick scene");
        pump(200);
        auto* swatch = visual(window.contentItem(), "overlayColorSwatch_5ce0c3");
        if (swatch) QMetaObject::invokeMethod(swatch, "clicked");
        check(swatch && swatch->property("checked").toBool()
              && colorSheet->property("draft").value<QColor>() == QColor("#5ce0c3"),
              "palette selection updates draft and keeps a visible selected state");
        // 再次点击同一颜色仍保持选中，不能被按钮默认的切换状态取消。
        if (swatch) QMetaObject::invokeMethod(swatch, "clicked");
        check(swatch && swatch->property("checked").toBool(), "selected swatch remains selected on repeat click");
        pump(150);
        const QString motionCaptures = qEnvironmentVariable("FRAME_LAB_MOTION_CAPTURE_DIR");
        if (!motionCaptures.isEmpty())
            check(window.grabWindow().save(QDir(motionCaptures).filePath("color-palette-selected.png")), "color palette screenshot saved");
        if(colorSheet) { colorSheet->setProperty("alphaPercent",0); QMetaObject::invokeMethod(colorSheet,"apply"); }
        check(colorSheet && colorSheet->property("visible").toBool() && oc->settings().backgroundOpacity==0,
              "apply commits immediately while the popup finishes its exit transition");
        QElapsedTimer colorCloseWait;colorCloseWait.start();
        while(colorSheet && colorSheet->property("visible").toBool() && colorCloseWait.elapsed()<1500)pump(10);
        check(colorSheet && !colorSheet->property("visible").toBool() && oc->settings().backgroundOpacity==0,"transparent background applies from the real color popup");
        QMetaObject::invokeMethod(overlayContent,"openFullPreview");pump(200);
        QQuickWindow* full=nullptr;
        for(auto* candidate:QGuiApplication::allWindows()) if(candidate->objectName()=="quickOverlayFullPreview") full=qobject_cast<QQuickWindow*>(candidate);
        check(full && full->isVisible() && full->geometry()==window.screen()->geometry(),"full settings preview covers the actual current display geometry");
        check(full && !full->property("snapshot").toUrl().isEmpty(),"full preview receives a transient blurred screenshot");
        if(full) {
            full->grabWindow().save("overlay-studio-full-preview.png");
            auto* preview=visual(full->contentItem(),"fullscreenOverlayItem");
            if(preview) {
                const QPointF before=preview->position();
                const QPointF press=before+QPointF(10,10),end=press+QPointF(100,70);
                QMouseEvent down(QEvent::MouseButtonPress,press,press+QPointF(full->position()),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                QApplication::sendEvent(full,&down);
                QMouseEvent move(QEvent::MouseMove,end,end+QPointF(full->position()),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
                QApplication::sendEvent(full,&move);bridge->refresh();pump(30);
                std::cout<<"DRAG before="<<before.x()<<","<<before.y()<<" after="<<preview->x()<<","<<preview->y()
                         <<" dimensions="<<preview->width()<<","<<preview->height()<<" screen="<<full->width()<<","<<full->height()
                         <<" positioning="<<full->property("positioning").toBool()<<'\n';
                check((preview->position()-before-QPointF(100,70)).manhattanLength()<2,"full preview drag remains stable across live-data refresh");
                QMouseEvent up(QEvent::MouseButtonRelease,end,end+QPointF(full->position()),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
                QApplication::sendEvent(full,&up);pump(30);
                check((preview->position()-before-QPointF(100,70)).manhattanLength()<2,"full preview release persists the dragged position without snapping back");
            }
            QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
            QApplication::sendEvent(full,&escape);pump(100);
            check(!full->isVisible() && full->property("snapshot").toUrl().isEmpty(),"Escape exits full preview and releases the desktop snapshot");
        }
        oc->applySettings(old);bridge->refresh();
    }
    if (metricSheet) QMetaObject::invokeMethod(metricSheet,"open");pump(100);
    {
        auto* metrics = visual(window.contentItem(), "quickOverlayMetrics");
        auto* font = visual(window.rootObject(), "quick_overlayFontCombo");
        QQmlComponent counter(window.engine());
        counter.setData("import QtQuick\nConnections { target: null; property int changes: 0; function onModelChanged() { changes++ } }", QUrl());
        std::unique_ptr<QObject> metricCounter(counter.create()), fontCounter(counter.create());
        if (metricCounter) metricCounter->setProperty("target", QVariant::fromValue(metrics));
        if (fontCounter) fontCounter->setProperty("target", QVariant::fromValue(font));
        auto* sensorStatus = window.businessController()->findChild<QLabel*>("overlaySensorStatus");
        sensorStatus->setText("独立状态更新测试"); bridge->refresh(); pump(30);
        check(metrics && metricCounter && fontCounter && metricCounter->property("changes").toInt() == 0
            && fontCounter->property("changes").toInt() == 0, "status sampling never resets metric or font models");
        const auto fontOptions = bridge->data().value("overlayFontCombo");
        window.navigate(1); pump(30); window.navigate(2); pump(30);
        check(bridge->data().value("overlayFontCombo") == fontOptions
            && fontCounter->property("changes").toInt() == 0, "page roundtrip keeps inactive values and stable font options");
    }
    if (metricList->count() > 1) {
        const QString firstId = metricList->item(0)->data(Qt::UserRole).toString();
        check(bridge->moveMetric(0, 1) && metricList->item(1)->data(Qt::UserRole).toString() == firstId, "Quick metric reordering preserves sensor identity");
        bridge->moveMetric(1, 0);
        bridge->selectMetric(0);
        const bool oldCheck = metricList->item(0)->checkState() == Qt::Checked;
        bridge->checkMetric(0, !oldCheck);
        check((metricList->item(0)->checkState() == Qt::Checked) != oldCheck, "Quick metric checkbox updates original selection");
        bridge->checkMetric(0, oldCheck);
    }
    check(!visual(window.rootObject(), "quickNav_3"), "offline workspace has no community navigation entry");
    window.navigate(0); pump(100);
    window.businessController()->statusBar()->showMessage("短时提示测试");
    check(window.rootObject()->property("toastText").toString() == "短时提示测试", "status messages forwarded without permanent footer");
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(window.winId());
    RECT bounds{}; GetWindowRect(hwnd, &bounds);
    const POINT probes[] = {{bounds.left + 2, (bounds.top + bounds.bottom) / 2},
                            {bounds.right - 2, (bounds.top + bounds.bottom) / 2},
                            {(bounds.left + bounds.right) / 2, bounds.top + 2},
                            {(bounds.left + bounds.right) / 2, bounds.bottom - 2}};
    const int edges[] = {HTLEFT, HTRIGHT, HTTOP, HTBOTTOM};
    for (int i = 0; i < 4; ++i) check(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(probes[i].x, probes[i].y)) == edges[i], "edge resize hit test stays available");
    // 使用真实客户区坐标，验证帮助按钮不会被原生拖动区吞掉。
    POINT menuPoint{qRound(80 * window.devicePixelRatio()), qRound(22 * window.devicePixelRatio())};
    ClientToScreen(hwnd, &menuPoint);
    check(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(menuPoint.x, menuPoint.y)) == HTCLIENT,
          "help button keeps native client input");
    POINT dragPoint{qRound(120 * window.devicePixelRatio()), qRound(22 * window.devicePixelRatio())};
    ClientToScreen(hwnd, &dragPoint);
    check(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(dragPoint.x, dragPoint.y)) == HTCAPTION,
          "released title area supports native window dragging");
#endif
    window.toggleMaximized(); pump(200); window.toggleMaximized(); pump(200);
    // 新直接值模型的临时历史端到端验证，不操作用户真实历史。
    auto* experience=qobject_cast<PlayerExperience*>(window.rootObject()->property("playerExperience").value<QObject*>());
    check(experience!=nullptr,"direct player model exposed to Quick scene");
    if(experience) {
        BenchmarkSession fixture;fixture.gameName="Player fixture";fixture.testTime=QDateTime::currentDateTime().addDays(-1);
        fixture.resolution="1920x1080";fixture.graphicsPreset="High";fixture.cpuName="Test CPU";fixture.gpuName="Test GPU";
        fixture.rayTracingPreset="Off";fixture.upscalingMethod="None";fixture.upscalingQualityMode="Native";
        fixture.frames={{0,16.7},{1,45},{2,16.7}};fixture.result=BenchmarkAnalyzer().analyze(fixture.frames);
        fixture.hardwareSeries={{"fixture/cpu","Test CPU","CPU 总占用","cpuLoad","%",{{0,25},{1,40}}},
            {"fixture/gpu","Test GPU","GPU 核心温度","temperature",QString::fromUtf8("°C"),{{0,65},{1,66}}}};
        window.businessController()->playerHistory()->save(fixture); pump(250);experience->refresh();pump(250);
        check(!experience->history().isEmpty(),"direct model reads saved SQLite snapshot");
        experience->filter("Player fixture","1920",0);pump(250);check(experience->history().size()==1,"history game and configuration filtering");
        const auto id=BenchmarkHistoryStore::fingerprint(fixture);
        experience->showReport(id);pump(120);check(experience->report().value("game")=="Player fixture","same-scene report receives frozen session");
        check(experience->report().value("curve").toMap().value("unit")=="FPS"
            && experience->report().value("hardwarePlots").toList().size()==7,"report exposes FPS and seven hardware plot groups");
        experience->zoom(0,1);pump(250);check(experience->report().value("curve").toMap().value("right").toDouble()==1,"direct report zoom action");
        const auto sharePath=temporary.filePath("report.png");
        check(experience->saveReportImage(sharePath) && QImage(sharePath).size()==QSize(1440,900),"share image renders independently from live window");
        const int returnPage=window.currentPage();
        window.navigate(1);bridge->refresh();pump(100);
        auto* currentReportButton=visual(window.rootObject(),"quickCurrentTestReport");
        check(currentReportButton && currentReportButton->isVisible()
              && QMetaObject::invokeMethod(currentReportButton,"clicked"),"overview opens the current test report through its actual action");
        QElapsedTimer currentReportWait;currentReportWait.start();
        while(experience->reportLoading() && currentReportWait.elapsed()<4000)pump(10);
        check(experience->report().value("game").toString()==window.businessController()->playerResult().gameName
              && experience->report().value("game")!="Player fixture",
              "current report restores the completed test after another history report was browsed");
        if(auto* sheet=window.rootObject()->findChild<QObject*>("quickPlayerSheet"))QMetaObject::invokeMethod(sheet,"close");
        const QString layoutCaptures=qEnvironmentVariable("FRAME_LAB_TEST_LAYOUT_CAPTURE_DIR");
        if(!layoutCaptures.isEmpty()) {
            window.navigate(1);
            pump(180);
            check(window.grabWindow().save(QDir(layoutCaptures).filePath("performance-result.png")),"completed performance overview captured");
        }
        window.navigate(returnPage);pump(120);
        experience->remove(id);pump(250);experience->refresh(true);pump(250);check(experience->history().size()==1,"worker trash stores deleted payload");
        experience->restore(id);pump(250);experience->refresh(false);pump(250);check(experience->history().size()==1,"worker undo restores local session");
        experience->preset(0);auto* overlay=window.businessController()->findChild<OverlayController*>();
        check(overlay && overlay->settings().metricOrder==QStringList{"frame.currentFps","frame.displayedFps","frame.latency","frame.frameTimeMs","frame.onePercentLow"},"simple preset selects valid metric identities");
        check(overlay && !overlay->settings().showUnavailable && overlay->settings().hardwareDefaultsApplied,"preset never invents unavailable readings");
        experience->filter("not found","",0);pump(250);check(experience->history().isEmpty(),"history empty-filter state");
        window.navigate(1);pump(80);
        auto* mode=window.businessController()->findChild<QComboBox*>("sourceModeCombo");mode->setCurrentIndex(1);
        window.businessController()->findChild<QLineEdit*>("presentMonPathEdit")->setText(QDir(QCoreApplication::applicationDirPath()).filePath("FakePresentMon.exe"));
        const QString captureReleasePath = temporary.filePath("capture-release");
        qputenv("FRAME_LAB_TEST_CAPTURE_RELEASE", captureReleasePath.toLocal8Bit());
        experience->choose("long120","Workflow fixture");experience->start();
        // 夹具每帧100ms；曲线末帧序号1199证明1200帧已经进入业务。
        // 曲线保留最近120点，因此检查末端而不是点列表长度。
        // 不依赖100ms节流的界面标签刷新。
        // 检查之前假采集器不会按壁钟提前退出。
        const auto reachedFixtureGate = [&] {
            if (!chart) return false;
            const auto points = chart->curveSnapshot().value("points").toList();
            return !points.isEmpty() && points.last().toMap().value("x").toDouble()>=1199
                && points.last().toMap().value("y").toDouble()==10;
        };
        QElapsedTimer eligibilityWait; eligibilityWait.start();
        while (!reachedFixtureGate() && eligibilityWait.elapsed()<10000) pump(20);
        qunsetenv("FRAME_LAB_TEST_CAPTURE_RELEASE");
        check(reachedFixtureGate()
              && experience->busy() && !window.businessController()->playerHasResult(),
              "reaching eligibility gates does not end the performance recording");
        HardwareSensorSnapshot hardwareFixture;HardwareSensorValue cpuFixture;
        cpuFixture.hardwareId="fixture/cpu";cpuFixture.hardwareName="Test CPU";cpuFixture.hardwareType="Cpu";
        cpuFixture.id="fixture/cpu/load";cpuFixture.name="CPU Total";cpuFixture.sensorType="Load";
        cpuFixture.value=42;cpuFixture.available=true;hardwareFixture.sensors.append(cpuFixture);
        window.businessController()->findChild<OverlayController*>()->sensorSource()->snapshotReady(hardwareFixture);
        bridge->refresh();
        const auto livePlots=bridge->data().value("hardwarePlots").toList();
        check(livePlots.size()==7 && !livePlots.front().toMap().value("series").toList().isEmpty(),
              "active recording exposes hardware sample curves through the live page bridge");
        auto* performancePage=visual(window.rootObject(),"workspaceGameTestContent");
        for(int tab:{1,2,0}) {
            performancePage->setProperty("currentTab",tab);pump(50);
            check(experience->busy() && !window.businessController()->playerHasResult(),
                  "performance tab changes preserve the active recording and frozen environment");
            if(tab==1) {
                const auto* cpuCard=visual(performancePage,"hardwareTrendCard_cpuLoad");
                const auto* gpuCard=visual(performancePage,"hardwareTrendCard_gpuLoad");
                check(cpuCard && gpuCard && qAbs(cpuCard->y()-gpuCard->y())<.1
                      && qAbs(cpuCard->height()-gpuCard->height())<.1,
                      "hardware cards in the same row keep aligned edges with or without statistics");
            }
            const QString layoutCaptures=qEnvironmentVariable("FRAME_LAB_TEST_LAYOUT_CAPTURE_DIR");
            if(!layoutCaptures.isEmpty() && tab!=2) {
                pump(100);
                check(window.grabWindow().save(QDir(layoutCaptures).filePath(tab==1?"performance-recording-hardware.png":"performance-recording-overview.png")),"active performance page captured");
            }
        }
        QFile captureRelease(captureReleasePath);
        check(captureRelease.open(QIODevice::WriteOnly), "fixture exit is explicitly released after eligibility assertion");
        captureRelease.close();
        // 子进程退出才收尾，等待后台完成而非假定固定耗时。
        const auto resultReady=[&]{return window.businessController()->playerHasResult()
            && window.businessController()->playerResult().frames.size()>=1200;};
        QElapsedTimer completionWait;completionWait.start();
        while(!resultReady()&&completionWait.elapsed()<10000)pump(20);
        check(resultReady(),"capture exit finalizes the complete performance test");
        check(!window.businessController()->playerResult().hardwareSeries.empty(),
              "completed performance test retains its hardware recording");
        pump(3500);check(!experience->busy(),"automatic completion releases owned capture process");
        if (auto* reportSheet = window.rootObject()->findChild<QObject*>("quickPlayerSheet"))
            QMetaObject::invokeMethod(reportSheet, "close");
        pump(150);
        auto* owner = window.businessController();
        auto* overlayController = owner->findChild<OverlayController*>();
        auto settings = overlayController->settings();
        settings.enabled=false; settings.perGameProfiles=false; settings.launchRtssAutomatically=false;
        settings.autoDetectTarget=false; settings.targetProcessName="FrameTestGame.exe";
        settings.outputMode=OverlayOutputMode::ExternalWindow; settings.onlyWhenTargetForeground=false;
        overlayController->applySettings(settings);window.navigate(2);
        if(auto* page=visual(window.rootObject(),"workspaceOverlayContent")) page->setProperty("currentTab",0);
        pump(150);
        auto* settingsPanel = visual(window.rootObject(), "quickMonitoringSettings");
        check(settingsPanel && !settingsPanel->isVisible(), "monitoring off hides all overlay settings");
        auto* toggle = visual(window.rootObject(), "quickResidentMonitoringButton");
        check(toggle && toggle->isVisible(), "standalone monitoring button remains visible while settings are hidden");
        bridge->refresh();pump(50);
        check(!visual(window.rootObject(),"quick_overlayOutputStatus")
              && !visual(window.rootObject(),"quick_overlayRestoreOutputButton"),
              "overview removes redundant output status and RTSS repair button");
        window.grabWindow().save("resident-monitoring-off.png");
#ifdef Q_OS_WIN
        QTemporaryDir swapChainFixture;
        const auto swapMarker = swapChainFixture.filePath("chain.txt");
        const auto setChain = [&](char phase) {
            QFile marker(swapMarker);
            return marker.open(QIODevice::WriteOnly) && marker.write(&phase, 1) == 1;
        };
        check(setChain('1'), "initialize controlled resident chain");
        qputenv("FRAME_LAB_TEST_CAPTURE_SWITCH", QFile::encodeName(swapMarker));
        QProcess game;
        game.start(QDir(QCoreApplication::applicationDirPath()).filePath("FrameTestGame.exe"), {"--seconds","90"});
        check(game.waitForStarted(3000), "resident monitoring fixture game starts");
        owner->setProperty("residentMonitoringTestEnabled", true);
        settings.enabled=true;overlayController->applySettings(settings);
        QElapsedTimer monitorWait;monitorWait.start();
        while(!owner->findChild<QLabel*>("overlayMonitoringStatus")->text().contains("正在监测") && monitorWait.elapsed()<8000)pump(20);
        check(owner->findChild<QLabel*>("overlayMonitoringStatus")->text().contains("正在监测") && !experience->busy(),
              "enabled monitoring automatically captures without starting a performance test");
        qunsetenv("FRAME_LAB_TEST_CAPTURE_SWITCH");
        if(QSystemTrayIcon::isSystemTrayAvailable()) {
            window.preferences()->setCloseToTray(true); window.close(); pump(200);
            check(!window.isVisible() && owner->findChild<QLabel*>("overlayMonitoringStatus")->text().contains("正在监测"),
                  "tray hiding preserves active resident capture");
            window.restoreFromTray(); window.preferences()->setCloseToTray(false); pump(100);
        }
        check(owner->playerResult().gameName=="Workflow fixture", "monitoring does not overwrite the previous report");
        check(static_cast<FrameTimeChartWidget*>(owner->findChild<QChartView*>("frameTimeChartWidget"))->curveSnapshot().value("points").toList().isEmpty(),
              "casual monitoring does not build a performance curve");
        check(settingsPanel && !settingsPanel->isVisible(), "enabling monitoring keeps the overview selected");
        if(auto* page=visual(window.rootObject(),"workspaceOverlayContent")) page->setProperty("currentTab",1);
        pump(100);
        check(settingsPanel && settingsPanel->isVisible(),"overlay settings remain directly available on the second tab");
        window.grabWindow().save("resident-monitoring-on.png");
        check(setChain('0'), "pause primary chain but keep the capture process alive");
        QElapsedTimer transitionWait;
        transitionWait.start();
        while (owner->playerState() != "等待游戏画面" && transitionWait.elapsed() < 5000) pump(20);
        check(owner->playerState() == "等待游戏画面", "stalled resident capture reports waiting instead of active");
        owner->selectPlayerGame("FrameTestGame.exe", "Swap chain recovery fixture");
        owner->startPlayerTest();
        transitionWait.restart();
        while (!owner->playerState().contains("等待第一帧") && transitionWait.elapsed() < 5000) pump(20);
        pump(300);
        check(owner->playerBusy() && owner->playerState().contains("等待第一帧") && owner->playerHasResult(),
              "recording request stays pending on a stalled chain and preserves its previous report");
        check(setChain('2'), "replace primary chain inside the same game process");
        transitionWait.restart();
        while (!owner->playerState().contains("有效帧") && transitionWait.elapsed() < 7000) pump(20);
        check(owner->playerState().contains("有效帧"), "pending recording starts after replacement frames arrive");
        pump(500);
        owner->stopPlayerTest();
        transitionWait.restart();
        while (owner->playerBusy() && transitionWait.elapsed() < 8000) pump(20);
        const auto recovered = owner->playerResult();
        check(owner->playerHasResult() && recovered.gameName == "Swap chain recovery fixture"
              && !recovered.frames.empty()
              && std::all_of(recovered.frames.begin(), recovered.frames.end(),
                    [](const FrameData& frame) { return frame.frameTimeMs == 8.3; }),
              "switching chains saves a report with only replacement frames");
        owner->selectPlayerGame("FrameTestGame.exe", "Frame stall fixture");
        owner->startPlayerTest();
        transitionWait.restart();
        while (!owner->playerRecording() && transitionWait.elapsed()<7000) pump(20);
        check(owner->playerRecording() && setChain('0'), "stall all streams during active recording");
        transitionWait.restart();
        while (!owner->playerRecordingStalled() && transitionWait.elapsed()<6000) pump(20);
        check(owner->playerRecordingStalled(), "recording reports an active frame stall before auto-saving");
        transitionWait.restart();
        while (owner->playerBusy() && transitionWait.elapsed()<24000) pump(20);
        const auto interrupted=owner->playerResult();
        check(!owner->playerBusy() && game.state()==QProcess::Running && interrupted.gameName=="Frame stall fixture"
              && !interrupted.frames.empty() && interrupted.maximumFrameGapMs>=8000
              && owner->findChild<QLabel*>("resultFinishReasonLabel")->text().contains("采集中断"),
              "persistent frame stall auto-saves partial report with a measured tail gap while the game survives");
        check(setChain('2'), "resume frame delivery after auto-saving");
        transitionWait.restart();
        while (!owner->findChild<QLabel*>("overlayMonitoringStatus")->text().contains("正在监测")
               && transitionWait.elapsed()<7000) pump(20);
        experience->choose("FrameTestGame.exe","Resident fixture");pump(350);experience->start();pump(650);
        window.navigate(0);pump(150);window.showMinimized();pump(650);window.showNormal();window.navigate(2);pump(150);
        check(experience->busy(), "page switching and minimizing do not stop performance recording");
        experience->stop();
        QElapsedTimer manualWait;manualWait.start();
        while(experience->busy() && manualWait.elapsed()<8000)pump(20);
        pump(650);
        check(!experience->busy() && owner->findChild<QLabel*>("overlayMonitoringStatus")->text().contains("正在监测"),
              "manual test completion preserves resident monitoring");
        experience->choose("FrameTestGame.exe","Resident exit fixture");pump(350);experience->start();pump(650);
        settings.enabled=false;overlayController->applySettings(settings);pump(650);
        check(experience->busy() && owner->findChild<QLabel*>("overlayMonitoringStatus")->text().contains("正在记录"),
              "turning monitoring off does not stop the independent performance test");
        game.terminate();if(!game.waitForFinished(1500)){game.kill();game.waitForFinished(1500);}
        QElapsedTimer exitWait;exitWait.start();
        while((!owner->playerHasResult() || owner->playerResult().gameName!="Resident exit fixture")&&exitWait.elapsed()<10000)pump(20);
        check(owner->playerHasResult() && owner->playerResult().gameName=="Resident exit fixture"
              && owner->findChild<QLabel*>("resultFinishReasonLabel")->text().contains("游戏退出"),
              "fixture game exit automatically saves a locally reportable performance result");
        owner->setProperty("residentMonitoringTestEnabled", false);
#endif
    }
    {
        // 单独验证配置读取期间的开始/取消，不连接真实游戏，不写用户设置。
        auto* owner=window.businessController();
        // 上一场报告就绪时，采集子进程可能仍在退出；等待已有关闭流程完成再开始独立场景。
        QElapsedTimer configurationReady;configurationReady.start();
        auto* captureStart=owner->findChild<QPushButton*>("startCaptureButton");
        while(!captureStart->isEnabled() && configurationReady.elapsed()<5000)pump(20);
        check(captureStart->isEnabled(),"previous capture finishes before independent configuration scenario");
        QTemporaryDir configurationFiles;
        QDir directory(configurationFiles.path());
        directory.mkpath("Auto/Binaries/Win64");directory.mkpath("Auto/Saved/Config/Windows");
        QFile ini(configurationFiles.filePath("Auto/Saved/Config/Windows/GameUserSettings.ini"));
        ini.open(QIODevice::WriteOnly);
        ini.write("[/Script/Engine.GameUserSettings]\nResolutionSizeX=2560\nResolutionSizeY=1440\nbRayTracingEnabled=True\nUpscalingMethod=DLSS\nUpscalingQualityMode=Quality\n[ScalabilityGroups]\nsg.ViewDistanceQuality=3\nsg.ShadowQuality=3\nsg.TextureQuality=3\nsg.EffectsQuality=3\n");
        ini.close();
        const QString executable=configurationFiles.filePath("Auto/Binaries/Win64/Auto-Win64-Shipping.exe");
        owner->selectPlayerGame("configuration-fixture.exe","Configuration fixture");
        environment->detectGameConfiguration(executable);
        owner->startPlayerTest();
        check(owner->playerBusy() && owner->playerState().contains("配置"),
              "one-click start waits for pending game configuration before capture");
        owner->stopPlayerTest();pump(150);
        check(!owner->playerBusy() && !environment->isConfigurationPending(),
              "canceling a pending configuration start never starts a late capture");
        window.navigate(1);bridge->refresh();pump(150);
        const auto data=bridge->data().value("gameConfiguration").toMap();
        const auto detectedRows=data.value("rows").toList();
        bool hasResolution=false,hasShadow=false,hasPreset=false;
        for(const auto& row:detectedRows) {
            const auto entry=row.toMap();
            hasResolution|=entry.value("label")=="分辨率" && entry.value("value")=="2560x1440";
            hasShadow|=entry.value("label").toString().contains("阴影");
            hasPreset|=entry.value("label")=="画质预设";
        }
        check(data.value("status")=="已读取" && data.value("detailed").toBool()
              && detectedRows.size()>=5 && hasResolution && hasShadow && !hasPreset
              && data.value("details").toList().isEmpty(),
              "automatically detected graphics reach the player page");
        check(!data.contains("rules") && !data.contains("source")
              && !bridge->data().contains("importGameRulesButton")
              && !bridge->data().contains("databaseSettingsButton"),
              "player bridge omits rule maintenance and database setup");
        if(auto* sheet=window.rootObject()->findChild<QObject*>("quickPlayerSheet"))QMetaObject::invokeMethod(sheet,"close");
        window.navigate(1);
        if(auto* page=visual(window.rootObject(),"workspaceGameTestContent")) {
            page->setProperty("currentTab",2);
            if(auto* content=page->property("contentItem").value<QQuickItem*>())content->setProperty("contentY",0);
        }
        const QString captures=qEnvironmentVariable("FRAME_LAB_CONFIGURATION_CAPTURE_DIR");
        if(!captures.isEmpty()) {
            pump(180);check(window.grabWindow().save(QDir(captures).filePath("configuration-auto.png")),"automatic configuration screenshot saved");
        }
    }
    if (app.arguments().contains("--interactive")) {
        window.setPosition(QPoint(60,60)); window.resize(1280,840); window.show();
        return app.exec();
    }
    window.close();
    // 退出会等待最后一次报告写库和采集子进程停止，不以固定200ms假定完成。
    QElapsedTimer closeWait;closeWait.start();
    while(window.isVisible() && closeWait.elapsed()<8000)pump(20);
    check(!window.isVisible(), "close coordinates shutdown with the existing business controller");
    check(qmlProblems.isEmpty(), "all page interactions complete without QML binding warnings");
    qInstallMessageHandler(nullptr);
    return failures ? 1 : 0;
}
