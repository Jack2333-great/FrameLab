#include "overlay/HardwareSensorSource.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QThread>
#include <functional>
#include <iostream>

bool waitUntil(const std::function<bool()>& predicate, int timeoutMs = 12000)
{
    QElapsedTimer timer; timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(); QThread::msleep(5);
    }
    return predicate();
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().filter("--interval-ms=").size()) {
        // 故意不退出的控制台辅助进程：逼出异步 terminate 超时/kill 分支。
        QTimer output;
        QObject::connect(&output, &QTimer::timeout, &app, [] {
            std::cout << R"({"type":"snapshot","sensors":[{"id":"fixture","name":"Fixture","value":1}]})" << std::endl;
        });
        output.start(30);
        return app.exec();
    }
    std::cout << std::unitbuf;
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n'; if (!ok) ++failures;
    };

    const QByteArray sample = R"({"type":"snapshot","timestampUtc":"2026-09-19T12:00:00.000Z","sensors":[{"id":"/cpu/0/load/0","hardwareId":"/cpu/0","hardwareName":"CPU","hardwareType":"Cpu","name":"CPU Total","sensorType":"Load","unit":"%","value":42.5,"min":1.0,"max":90.0},{"id":"/cpu/0/temp/0","hardwareId":"/cpu/0","hardwareName":"CPU","hardwareType":"Cpu","name":"CPU Package","sensorType":"Temperature","unit":"°C","value":null,"min":null,"max":null}]})";
    HardwareSensorSnapshot parsed;
    QString error;
    check(HardwareSensorSource::parseSnapshot(sample, parsed, &error)
          && parsed.sensors.size() == 2 && parsed.sensors[0].available
          && !parsed.sensors[1].available && parsed.sensors[0].value == 42.5,
          "snapshot parser preserves available and unavailable sensors");
    HardwareSensorSnapshot unchanged = parsed;
    check(!HardwareSensorSource::parseSnapshot("not-json", unchanged, &error)
          && unchanged.sensors.size() == 2,
          "invalid JSON is rejected without replacing caller snapshot");

    if (argc < 2 || !QFileInfo::exists(QString::fromLocal8Bit(argv[1]))) {
        check(false, "published hardware bridge exists");
        return failures ? 1 : 0;
    }
    const QString bridge = QString::fromLocal8Bit(argv[1]);
    QProcess once;
    once.start(bridge, {"--once"});
    check(once.waitForStarted(3000) && once.waitForFinished(20000),
          "self-contained hardware bridge runs once");
    HardwareSensorSnapshot live;
    check(HardwareSensorSource::parseSnapshot(once.readAllStandardOutput().trimmed(), live, &error)
          && live.sensors.size() >= 20,
          "live bridge returns a substantial sensor catalog");
    bool cpu = false, coreClock = false, gpu = false, temperature = false;
    for (const auto& sensor : live.sensors) {
        cpu |= sensor.hardwareType == "Cpu";
        gpu |= sensor.hardwareType.startsWith("Gpu");
        temperature |= sensor.sensorType == "Temperature";
        coreClock |= sensor.hardwareType == "Cpu" && sensor.sensorType == "Clock"
                  && sensor.name.contains("Core", Qt::CaseInsensitive);
    }
    check(cpu && coreClock && gpu && temperature,
          "current machine exposes CPU core clocks, temperatures and GPU sensors");

    HardwareSensorSource source;
    source.setProgramPath(bridge);
    bool received = false;
    int reportedErrors = 0;
    QObject::connect(&source, &HardwareSensorSource::statusChanged, &app,
                     [&](const QString&, bool isError) { if (isError) ++reportedErrors; });
    QObject::connect(&source, &HardwareSensorSource::snapshotReady, &app,
                     [&](const HardwareSensorSnapshot& snapshot) { received = !snapshot.sensors.isEmpty(); });
    QElapsedTimer callCost; callCost.start();
    source.start(200);
    check(callCost.elapsed() < 100, "start returns without synchronous process waiting");
    check(waitUntil([&] { return received; }), "Qt source receives asynchronous bridge snapshot");
    const int errorsBeforeStop = reportedErrors;
    callCost.restart(); source.stop();
    check(callCost.elapsed() < 100, "stop returns immediately while helper exits asynchronously");
    check(waitUntil([&] { return !source.isRunning(); }, 4000), "Qt source stops helper cleanly");
    check(reportedErrors == errorsBeforeStop, "intentional stop does not report a process crash");
    // 用户主动停止与真正启动失败必须区分，不能把所有错误一起屏蔽。
    source.setProgramPath(bridge + ".missing");
    source.start(200);
    check(reportedErrors > errorsBeforeStop, "missing helper still reports an error");
    source.stop();
    source.setProgramPath(app.applicationFilePath());
    received = false; source.start(200);
    check(waitUntil([&] { return received; }, 4000), "slow helper fixture starts");
    const int raceErrors = reportedErrors;
    callCost.restart(); source.stop(); source.start(200);
    check(callCost.elapsed() < 100, "immediate stop-start race does not block navigation");
    received = false;
    check(waitUntil([&] { return received; }, 4000), "restart waits for prior helper and resumes snapshots");
    source.stop(); source.stop();
    check(waitUntil([&] { return !source.isRunning(); }, 4000)
        && reportedErrors == raceErrors, "repeated stop and timeout kill never report intentional crash");
    return failures ? 1 : 0;
}
