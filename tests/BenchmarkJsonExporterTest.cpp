#include "core/BenchmarkJsonExporter.h"
#include "core/BenchmarkJsonLoader.h"
#include "core/BenchmarkProtocol.h"

#include <cmath>
#include <iostream>

#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTime>

bool nearlyEqual(
    double left,
    double right,
    double tolerance = 0.0001)
{
    return std::abs(left - right) <= tolerance;
}

BenchmarkSession createJsonTestSession()
{
    BenchmarkSession session;
    session.dataSource = BenchmarkDataSource::PresentMon;
    session.formatVersion = BenchmarkFormat::CurrentSchemaVersion;
    session.clientVersion = BenchmarkFormat::ClientVersion;
    session.analyzerVersion = BenchmarkFormat::AnalyzerVersion;
    BenchmarkProtocol::stampCurrent(session);
    session.gameName = QStringLiteral("测试 \"游戏\"");
    session.resolution = QStringLiteral("3840x2160");
    session.graphicsPreset = QStringLiteral("Ultra");
    session.rayTracingEnabled = true;
    session.rayTracingPreset = QStringLiteral("Psycho");
    session.upscalingMethod = QStringLiteral("DLSS");
    session.upscalingQualityMode = QStringLiteral("Quality");
    session.savedGameSettings={{"来源文件","cs2_video.txt"},{"MSAA","4×"},{"显示模式","全屏窗口化（已保存）"},
        {"识别规则","cs2"},{"规则库版本","2"}};
    session.cpuName = QStringLiteral("测试 CPU");
    session.gpuName = QStringLiteral("测试 GPU");
    session.testTime = QDateTime(
        QDate(2026, 8, 8),
        QTime(12, 34, 56, 789));

    session.frames = {
        {10.0, 10.0},
        {11.0, 20.0}
    };

    session.result.frameCount = 2;
    session.result.averageFrameTimeMs = 15.0;
    session.result.averageFps = 1000.0 / 15.0;
    session.result.minFps = 50.0;
    session.result.maxFps = 100.0;
    session.result.onePercentLowFps = 50.0;
    session.result.zeroPointOnePercentLowFps = 50.0;
    session.result.p95FrameTimeMs = 20.0;
    session.result.p99FrameTimeMs = 20.0;

    return session;
}

int main()
{
    QTemporaryDir temporaryDirectory;

    if (!temporaryDirectory.isValid()) {
        std::cerr
            << "BenchmarkJsonExporter temporary-directory setup failed.\n";
        return 1;
    }

    const QString filePath =
        temporaryDirectory.filePath("benchmark.json");

    QFile oldFile(filePath);

    if (!oldFile.open(
            QIODevice::WriteOnly
            | QIODevice::Truncate)
        || oldFile.write("OLD CONTENT") < 0) {
        std::cerr
            << "BenchmarkJsonExporter overwrite setup failed.\n";
        return 1;
    }

    oldFile.close();

    BenchmarkSession sourceSession =
        createJsonTestSession();
    sourceSession.displayFrames = {{10, false, 23.5, 5.0}, {20, true}, {30, false, -1.0, 6.5}};

    BenchmarkJsonExporter exporter;

    if (!exporter.exportSession(
            sourceSession,
            filePath)) {
        std::cerr
            << "BenchmarkJsonExporter valid export failed.\n";
        return 1;
    }

    QFile exportedFile(filePath);

    if (!exportedFile.open(QIODevice::ReadOnly)) {
        std::cerr
            << "BenchmarkJsonExporter result read failed.\n";
        return 1;
    }

    const QByteArray exportedBytes =
        exportedFile.readAll();

    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(
            exportedBytes,
            &parseError);

    if (parseError.error != QJsonParseError::NoError
        || !document.isObject()
        || exportedBytes.contains("OLD CONTENT")) {
        std::cerr
            << "BenchmarkJsonExporter parse or overwrite test failed.\n";
        return 1;
    }

    const QJsonObject rootObject =
        document.object();

    const QJsonObject sessionObject =
        rootObject.value("session").toObject();

    const QJsonObject formatObject =
        rootObject.value("format").toObject();

    const QJsonObject benchmarkObject =
        rootObject.value("benchmark").toObject();

    const QJsonObject resultObject =
        rootObject.value("result").toObject();

    const QJsonArray framesArray =
        rootObject.value("frames").toArray();
    const auto display = rootObject.value("displayFrames").toObject();

    const bool structureTestPassed =
        rootObject.size() == 6
        && display.value("version").toInt() == 1
        && display.value("samples").toArray().size() == 3
        && display.value("latency").toArray().size() == 2
        && formatObject.value("formatId").toString() == BenchmarkFormat::FormatId
        && formatObject.value("producer").toString() == BenchmarkFormat::Producer
        && formatObject.value("schemaVersion").toInt() == BenchmarkFormat::CurrentSchemaVersion
        && formatObject.value("dataSource").toString() == QStringLiteral("presentmon")
        && !formatObject.value("importedRecord").toBool()
        && benchmarkObject.value("protocolId").toString()==BenchmarkProtocol::ProtocolId
        && benchmarkObject.value("protocolVersion").toInt()==BenchmarkProtocol::CurrentProtocolVersion
        && benchmarkObject.value("scoreVersion").toInt()==BenchmarkProtocol::CurrentScoreVersion
        && nearlyEqual(benchmarkObject.value("durationMs").toDouble(),30.0)
        && benchmarkObject.value("score").toInt()==6000
        && !benchmarkObject.value("leaderboardCandidate").toBool()
        && sessionObject.value("gameName").toString()
               == QStringLiteral("测试 \"游戏\"")
        && sessionObject.value("resolution").toString()
               == QStringLiteral("3840x2160")
        && sessionObject.value("rayTracingEnabled").toBool()
        && sessionObject.value("testTime").toString()
               == QStringLiteral("2026-08-08T12:34:56.789")
        && resultObject.value("frameCount").toInt() == 2
        && nearlyEqual(
            resultObject.value("averageFrameTimeMs").toDouble(),
            15.0)
        && nearlyEqual(
            resultObject.value("averageFps").toDouble(),
            1000.0 / 15.0)
        && nearlyEqual(
            resultObject.value("p99FrameTimeMs").toDouble(),
            20.0)
        && framesArray.size() == 2
        && nearlyEqual(
            framesArray[0].toObject().value("frameIndex").toDouble(),
            10.0)
        && nearlyEqual(
            framesArray[0].toObject().value("frameTimeMs").toDouble(),
            10.0)
        && nearlyEqual(
            framesArray[1].toObject().value("frameIndex").toDouble(),
            11.0)
        && nearlyEqual(
            framesArray[1].toObject().value("frameTimeMs").toDouble(),
            20.0);

    if (!structureTestPassed) {
        std::cerr
            << "BenchmarkJsonExporter structure test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkJsonExporter structure and overwrite tests passed.\n";

    /*
     * 导出器和加载器必须使用完全相同的文件结构。
     * 这里执行一次保存后立即加载的往返测试。
     */
    BenchmarkJsonLoader loader;
    BenchmarkSession loadedSession;

    const bool roundTripTestPassed =
        loader.loadSession(filePath, loadedSession)
        && loadedSession.gameName == sourceSession.gameName
        && loadedSession.resolution == sourceSession.resolution
        && loadedSession.graphicsPreset == sourceSession.graphicsPreset
        && loadedSession.rayTracingEnabled
               == sourceSession.rayTracingEnabled
        && loadedSession.rayTracingPreset
               == sourceSession.rayTracingPreset
        && loadedSession.upscalingMethod
               == sourceSession.upscalingMethod
        && loadedSession.upscalingQualityMode
               == sourceSession.upscalingQualityMode
        && loadedSession.cpuName == sourceSession.cpuName
        && loadedSession.gpuName == sourceSession.gpuName
        && loadedSession.savedGameSettings == sourceSession.savedGameSettings
        && loadedSession.testTime == sourceSession.testTime
        && loadedSession.dataSource == BenchmarkDataSource::PresentMon
        && loadedSession.formatVersion == BenchmarkFormat::CurrentSchemaVersion
        && loadedSession.protocolId == BenchmarkProtocol::ProtocolId
        && canEnterLeaderboardValidation(loadedSession)
        && loadedSession.frames.size() == sourceSession.frames.size()
        && loadedSession.displayFrames.size() == 3
        && loadedSession.displayFrames[0].pcLatencyMs == 23.5 && loadedSession.displayFrames[0].presentLatencyMs == 5.0
        && loadedSession.displayFrames[1].generated && loadedSession.displayFrames[1].pcLatencyMs == -1.0
        && loadedSession.displayFrames[2].pcLatencyMs == -1.0 && loadedSession.displayFrames[2].presentLatencyMs == 6.5
        && loadedSession.result.frameCount
               == sourceSession.result.frameCount
        && nearlyEqual(
            loadedSession.result.averageFrameTimeMs,
            sourceSession.result.averageFrameTimeMs)
        && nearlyEqual(
            loadedSession.result.averageFps,
            sourceSession.result.averageFps);

    if (!roundTripTestPassed) {
        std::cerr
            << "BenchmarkJsonExporter round-trip test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkJsonExporter round-trip test passed.\n";

    BenchmarkSession importedSession;
    if (!loader.loadExportedSession(filePath, importedSession)
        || !importedSession.importedRecord
        || canEnterLeaderboardValidation(importedSession)) {
        std::cerr << "BenchmarkJsonExporter imported trust-boundary test failed.\n";
        return 1;
    }
    std::cout << "BenchmarkJsonExporter imported trust-boundary test passed.\n";

    if (exporter.exportSession(
            sourceSession,
            temporaryDirectory.path())) {
        std::cerr
            << "BenchmarkJsonExporter failure-path test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkJsonExporter failure-path test passed.\n";

    {
    auto document=QJsonDocument::fromJson(exporter.serialize(sourceSession)).object();
    auto sessionObject=document.value("session").toObject();
    sessionObject["savedGameSettings"]=QJsonObject{{"MSAA",4}};
    document["session"]=sessionObject;
    const auto beforeInvalid=loadedSession.savedGameSettings;
    if(loader.parse(QJsonDocument(document).toJson(),loadedSession) || loadedSession.savedGameSettings!=beforeInvalid) {
        std::cerr<<"Invalid settings attachment modified the caller.\n";return 1;
    }
    sessionObject["savedGameSettings"]=QJsonObject{{"MSAA",QString(513,'x')}};
    document["session"]=sessionObject;
    if(loader.parse(QJsonDocument(document).toJson(),loadedSession)) {
        std::cerr<<"Oversized settings attachment accepted.\n";return 1;
    }
    sessionObject.remove("savedGameSettings");document["session"]=sessionObject;
    if(!loader.parse(QJsonDocument(document).toJson(),loadedSession) || !loadedSession.savedGameSettings.isEmpty()) {
        std::cerr<<"Legacy session without settings attachment failed.\n";return 1;
    }
    std::cout<<"Saved settings type, size and legacy compatibility checks passed.\n";
    }
    {
        auto report = QJsonDocument::fromJson(exporter.serialize(sourceSession)).object();
        auto display = report.value("displayFrames").toObject();
        display["latency"] = QJsonArray{QJsonArray{3, 12.0, 2.0}};
        report["displayFrames"] = display;
        if (loader.parse(QJsonDocument(report).toJson(), loadedSession)) {
            std::cerr << "Latency attachment accepted an index outside display frames.\n";
            return 1;
        }
        display.remove("latency");
        report["displayFrames"] = display;
        if (!loader.parse(QJsonDocument(report).toJson(), loadedSession) || loadedSession.displayFrames.size() != 3
            || loadedSession.displayFrames.front().pcLatencyMs != -1.0) {
            std::cerr << "Legacy display samples without a latency attachment failed.\n";
            return 1;
        }
    }
    return 0;
}
