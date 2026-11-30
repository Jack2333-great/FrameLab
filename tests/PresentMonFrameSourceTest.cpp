#include "collector/PresentMonFrameSource.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <functional>
#include <iostream>
#include <vector>

// 运行事件循环等待信号，有超时上限，避免失败用例永远挂住测试。
bool waitUntil(const std::function<bool()>& done)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < 6000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
    return done();
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    if (argc != 2) return 2;
    const QString helper = QString::fromLocal8Bit(argv[1]);
    int failures = 0;
    auto expect = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        if (!ok) ++failures;
    };
    PresentMonFrameSource source;
    std::vector<FrameData> frames;
    QStringList errors;
    int stops = 0;
    QObject::connect(&source, &PresentMonFrameSource::frameReceived,
                     &app, [&](const FrameData& frame) { frames.push_back(frame); });
    QObject::connect(&source, &PresentMonFrameSource::captureError,
                     &app, [&](const QString& error) { errors.append(error); });
    QObject::connect(&source, &PresentMonFrameSource::captureStopped,
                     &app, [&] { ++stops; });
    auto reset = [&] { frames.clear(); errors.clear(); stops = 0; };
    expect(!source.isCapturing(), "initial idle");
    int authorizationRequests = 0;
    QObject::connect(&source, &PresentMonFrameSource::captureAuthorizationChanged,
        &app, [&](bool waiting) { if (waiting) ++authorizationRequests; });
    // 即使显式允许提权，自定义测试EXE也不能获得管理员启动通路。
    qputenv("FRAME_LAB_TEST_CAPTURE_DENIED", "1");
    source.startCapture(helper, "game.exe", 42, true);
    expect(waitUntil([&] { return stops == 1; }) && errors.size() == 1
           && errors.front().contains("requires elevated privilege")
           && authorizationRequests == 0 && frames.empty(), "custom executable never requests elevation");
    qunsetenv("FRAME_LAB_TEST_CAPTURE_DENIED");
    reset();
    source.stopCapture();
    expect(stops == 0, "idle stop has no duplicate signal");
    source.startCapture(QStringLiteral("missing.exe"), QStringLiteral("app"));
    expect(errors.size() == 1 && stops == 0, "invalid path rejected before launch");
    reset();
    source.startCapture(helper, QStringLiteral("  "));
    expect(errors.size() == 1 && !source.isCapturing(), "empty target rejected");
    // 同一对象运行两次，验证解析器帧序号和缓冲区都正确重置。
    for (int run = 0; run < 2; ++run) {
        reset();
        source.startCapture(helper, QStringLiteral("normal target with spaces"));
        expect(waitUntil([&] { return stops == 1; }), "normal capture completes");
        expect(errors.isEmpty() && !source.isCapturing(), "normal capture clean state");
        expect(frames.size() == 3 && frames[0].frameIndex == 0
               && frames[0].frameTimeMs == 16.7 && frames[1].frameIndex == 1
               && frames[1].frameTimeMs == 20 && frames[2].frameIndex == 2
               && frames[2].frameTimeMs == 25, "split output, invalid frames, final tail and restart");
    }
    for (const QString mode : {QStringLiteral("bad-header"), QStringLiteral("empty"),
                               QStringLiteral("long-line"), QStringLiteral("error"),
                               QStringLiteral("crash")}) {
        reset();
        source.startCapture(helper, mode);
        expect(waitUntil([&] { return stops == 1; }), "error capture completes once");
        expect(errors.size() == 1 && !source.isCapturing(), "error is reported once");
        if (mode == QStringLiteral("error"))
            expect(errors.front().contains(QStringLiteral("simulated failure")), "stderr diagnostic retained");
        else if (mode != QStringLiteral("crash"))
            expect(frames.empty(), "bad output emits no frames");
    }
    reset();
    int heartbeats=0;QTimer heartbeat;heartbeat.setInterval(1);
    QObject::connect(&heartbeat,&QTimer::timeout,&app,[&]{++heartbeats;});heartbeat.start();
    source.startCapture(helper,QStringLiteral("burst"));
    expect(waitUntil([&]{return stops==1;})&&frames.size()==10001
           &&frames.back().frameIndex==10000&&frames.back().frameTimeMs==17,
           "burst PID/swapchain isolation and final-tail drain");
    heartbeat.stop();
    expect(heartbeats>1,"burst processing returns to event loop");
    expect(source.selectedStreamDescription().contains("0x1"), "dominant stream wins instead of first auxiliary frame");
    reset();
    source.startCapture(helper, "ambiguous");
    expect(waitUntil([&] { return stops == 1; }) && frames.empty() && errors.size() == 1,
           "ambiguous swap chains stop rather than mixing or guessing");
    {
        std::vector<DisplayedFrame> displayed;
        const auto connection = QObject::connect(&source, &PresentMonFrameSource::displayedFrameReceived,
            &app, [&](const DisplayedFrame& frame) { displayed.push_back(frame); });
        reset();
        qputenv("FRAME_LAB_TEST_REFLEX_MARKERS", "1");
        source.startCapture(helper, "reflex", 42);
        expect(waitUntil([&] { return stops == 1; }) && errors.isEmpty()
            && frames.size() == 2 && frames.front().frameTimeMs == 45 && frames.back().presentTimeMs == 90
            && displayed.size() == 4 && displayed.front().timeMs == 30 && displayed.back().timeMs == 75,
            "Reflex markers isolate PID and frame IDs while the display stream retains all timestamps");
        expect(displayed.size() == 4 && displayed[0].pcLatencyMs == 27.5 && displayed[0].presentLatencyMs == 5
            && displayed[1].pcLatencyMs == -1 && displayed[2].pcLatencyMs == -1 && displayed[2].presentLatencyMs == -1,
            "display rows retain distinct valid latency signals and reject missing or invalid values");
        qunsetenv("FRAME_LAB_TEST_REFLEX_MARKERS");
        QObject::disconnect(connection);
    }
    QTemporaryDir temp;
    const QString switchPath = temp.filePath("switch-chain.txt");
    qputenv("FRAME_LAB_TEST_CAPTURE_SWITCH", QFile::encodeName(switchPath));
    auto changePhase = [&](char phase) {
        QFile marker(switchPath);
        return marker.open(QIODevice::WriteOnly) && marker.write(&phase, 1) == 1;
    };
    reset();
    int replacements = 0;
    size_t beforeReplacement = 0;
    QObject::connect(&source, &PresentMonFrameSource::streamReplaced, &app, [&] {
        ++replacements;
        beforeReplacement = frames.size();
    });
    expect(changePhase('1'), "initialize controlled resident chain");
    source.startCapture(helper, "resident", 42);
    expect(waitUntil([&] { return !frames.empty(); }) && source.hasRecentFrame()
           && source.selectedStreamDescription().contains("0x1"),
           "resident primary chain selected despite competing helper chain");
    qunsetenv("FRAME_LAB_TEST_CAPTURE_SWITCH");
    expect(changePhase('0') && waitUntil([&] { return !source.hasRecentFrame(); })
           && replacements == 0 && source.isCapturing(), "stale chain and foreign PID do not publish fresh frames");
    expect(changePhase('2') && waitUntil([&] { return replacements == 1 && frames.size() > beforeReplacement; })
           && beforeReplacement > 0 && frames[beforeReplacement - 1].frameTimeMs == 16.7
           && frames[beforeReplacement].frameTimeMs == 8.3
           && frames[beforeReplacement].frameIndex == double(beforeReplacement)
           && source.hasRecentFrame() && source.selectedStreamDescription().contains("0x2"),
           "same PID recovers to new chain, signals boundary before first new frame and preserves sequence");
    source.stopCapture();
    expect(waitUntil([&] { return stops == 1; }) && errors.isEmpty() && !source.hasRecentFrame(),
           "recovered capture stops cleanly");
    reset();
    source.startCapture(helper, QStringLiteral("hold"));
    expect(waitUntil([&] { return frames.size() >= 2; }), "holding process produces frames");
    source.startCapture(helper, QStringLiteral("normal"));
    expect(errors.size() == 1 && source.isCapturing(), "duplicate start rejected without reset");
    errors.clear();
    source.stopCapture();
    source.stopCapture();
    expect(waitUntil([&] { return stops == 1; }) && errors.isEmpty(), "async stop and duplicate stop");
    reset();
    source.startCapture(helper, QStringLiteral("hold"));
    source.stopCapture();
    expect(waitUntil([&] { return stops == 1; }) && errors.isEmpty(), "stop during starting");
    // 存在但不是可执行文件，触发真实 QProcess FailedToStart。
    QFile invalid(temp.filePath(QStringLiteral("invalid.exe")));
    if (!invalid.open(QIODevice::WriteOnly)) return 2;
    invalid.write("not an executable");
    invalid.close();
    reset();
    source.startCapture(invalid.fileName(), QStringLiteral("app"));
    expect(waitUntil([&] { return stops == 1; }) && errors.size() == 1
           && !source.isCapturing(), "failed launch signals and state cleanup");
    // 析构时仍运行的子进程也必须被回收。
    { PresentMonFrameSource temporary;
      temporary.startCapture(helper, QStringLiteral("hold"));
      QCoreApplication::processEvents(); }
    expect(true, "destruction during capture returns");
    return failures == 0 ? 0 : 1;
}
