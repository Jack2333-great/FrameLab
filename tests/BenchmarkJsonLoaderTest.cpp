#include "core/BenchmarkJsonLoader.h"
#include "core/BenchmarkProtocol.h"

#include <cmath>
#include <iostream>

#include <QByteArray>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

/*
 * 判断两个浮点数是否足够接近。
 *
 * 浮点数计算可能存在很小的误差，
 * 因此不直接使用 == 比较。
 */
bool nearlyEqual(
    double left,
    double right,
    double tolerance = 0.0001)
{
    return std::abs(left - right) <= tolerance;
}

/*
 * 创建一份结构完整、字段合法的测试 JSON。
 *
 * 后面的失败场景会从这份合法数据出发，
 * 只修改一个字段，以便准确判断验证规则。
 */
QJsonObject createValidRootObject()
{
    QJsonObject sessionObject;
    sessionObject["gameName"] = QStringLiteral("测试游戏");
    sessionObject["resolution"] = QStringLiteral("2560x1440");
    sessionObject["graphicsPreset"] = QStringLiteral("Ultra");
    sessionObject["rayTracingEnabled"] = true;
    sessionObject["rayTracingPreset"] = QStringLiteral("High");
    sessionObject["upscalingMethod"] = QStringLiteral("DLSS");
    sessionObject["upscalingQualityMode"] =
        QStringLiteral("Quality");
    sessionObject["cpuName"] = QStringLiteral("Test CPU");
    sessionObject["gpuName"] = QStringLiteral("Test GPU");
    sessionObject["testTime"] =
        QStringLiteral("2026-07-28T12:34:56.789");

    QJsonObject resultObject;
    resultObject["frameCount"] = 2;
    resultObject["averageFrameTimeMs"] = 15.0;
    resultObject["averageFps"] = 1000.0 / 15.0;
    resultObject["minFps"] = 50.0;
    resultObject["maxFps"] = 100.0;
    resultObject["onePercentLowFps"] = 50.0;
    resultObject["zeroPointOnePercentLowFps"] = 50.0;
    resultObject["p95FrameTimeMs"] = 20.0;
    resultObject["p99FrameTimeMs"] = 20.0;

    QJsonArray framesArray;
    framesArray.append(
        QJsonObject {
            {"frameIndex", 1.0},
            {"frameTimeMs", 10.0}
        });
    framesArray.append(
        QJsonObject {
            {"frameIndex", 2.0},
            {"frameTimeMs", 20.0}
        });

    QJsonObject rootObject;
    rootObject["session"] = sessionObject;
    rootObject["result"] = resultObject;
    rootObject["frames"] = framesArray;

    return rootObject;
}

/*
 * 把指定 JSON 对象写入临时测试文件。
 */
bool writeJsonFile(
    const QString& filePath,
    const QJsonObject& rootObject)
{
    QFile file(filePath);

    if (!file.open(
            QIODevice::WriteOnly
            | QIODevice::Truncate)) {
        return false;
    }

    const QByteArray jsonData =
        QJsonDocument(rootObject)
            .toJson(QJsonDocument::Indented);

    return file.write(jsonData) == jsonData.size()
        && file.flush()
        && file.error() == QFileDevice::NoError;
}

int main()
{
    /*
     * QTemporaryDir 会为测试建立临时目录，
     * 测试程序结束时会自动删除其中的文件。
     */
    QTemporaryDir temporaryDirectory;

    if (!temporaryDirectory.isValid()) {
        std::cerr
            << "BenchmarkJsonLoader temporary-directory setup failed.\n";
        return 1;
    }

    BenchmarkJsonLoader loader;

    /*
     * 首先验证完整合法 JSON 可以恢复为 BenchmarkSession。
     */
    const QString validFilePath =
        temporaryDirectory.filePath("valid-session.json");

    if (!writeJsonFile(
            validFilePath,
            createValidRootObject())) {
        std::cerr
            << "BenchmarkJsonLoader valid-file setup failed.\n";
        return 1;
    }

    BenchmarkSession loadedSession;

    const bool validLoadSucceeded =
        loader.loadSession(
            validFilePath,
            loadedSession);

    const bool validLoadTestPassed =
        validLoadSucceeded
        && loadedSession.dataSource == BenchmarkDataSource::LegacyUnverified
        && loadedSession.formatVersion == 0
        && !canEnterLeaderboardValidation(loadedSession)
        && loadedSession.rayTracingKnown
        && loadedSession.gameName == QStringLiteral("测试游戏")
        && loadedSession.resolution == QStringLiteral("2560x1440")
        && loadedSession.graphicsPreset == QStringLiteral("Ultra")
        && loadedSession.rayTracingEnabled
        && loadedSession.rayTracingPreset == QStringLiteral("High")
        && loadedSession.upscalingMethod == QStringLiteral("DLSS")
        && loadedSession.upscalingQualityMode
               == QStringLiteral("Quality")
        && loadedSession.cpuName == QStringLiteral("Test CPU")
        && loadedSession.gpuName == QStringLiteral("Test GPU")
        && loadedSession.testTime.isValid()
        && loadedSession.frames.size() == 2
        && nearlyEqual(
            loadedSession.frames[0].frameIndex,
            1.0)
        && nearlyEqual(
            loadedSession.frames[0].frameTimeMs,
            10.0)
        && nearlyEqual(
            loadedSession.frames[1].frameIndex,
            2.0)
        && nearlyEqual(
            loadedSession.frames[1].frameTimeMs,
            20.0)
        && loadedSession.result.frameCount == 2
        && nearlyEqual(
            loadedSession.result.averageFrameTimeMs,
            15.0)
        && nearlyEqual(
            loadedSession.result.averageFps,
            1000.0 / 15.0)
        && nearlyEqual(loadedSession.result.minFps, 50.0)
        && nearlyEqual(loadedSession.result.maxFps, 100.0)
        && nearlyEqual(
            loadedSession.result.onePercentLowFps,
            50.0)
        && nearlyEqual(
            loadedSession.result.zeroPointOnePercentLowFps,
            50.0)
        && nearlyEqual(
            loadedSession.result.p95FrameTimeMs,
            20.0)
        && nearlyEqual(
            loadedSession.result.p99FrameTimeMs,
            20.0);

    if (!validLoadTestPassed) {
        std::cerr
            << "BenchmarkJsonLoader valid-session test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkJsonLoader valid-session test passed.\n";

    /*
     * 加载失败时不应该覆盖调用者原有的 Session。
     *
     * 这里把第一帧时间改成 0，
     * Loader 应该拒绝文件并保留 sentinelSession。
     */
    QJsonObject invalidFrameRoot =
        createValidRootObject();

    QJsonArray invalidFrames =
        invalidFrameRoot.value("frames").toArray();

    QJsonObject invalidFirstFrame =
        invalidFrames[0].toObject();

    invalidFirstFrame["frameTimeMs"] = 0.0;
    invalidFrames[0] = invalidFirstFrame;
    invalidFrameRoot["frames"] = invalidFrames;

    const QString invalidFrameFilePath =
        temporaryDirectory.filePath("invalid-frame.json");

    if (!writeJsonFile(
            invalidFrameFilePath,
            invalidFrameRoot)) {
        std::cerr
            << "BenchmarkJsonLoader invalid-frame setup failed.\n";
        return 1;
    }

    BenchmarkSession sentinelSession;
    sentinelSession.gameName = QStringLiteral("保留原会话");
    sentinelSession.result.frameCount = 99;

    const bool invalidFrameRejected =
        !loader.loadSession(
            invalidFrameFilePath,
            sentinelSession);

    if (!invalidFrameRejected
        || sentinelSession.gameName
               != QStringLiteral("保留原会话")
        || sentinelSession.result.frameCount != 99) {
        std::cerr
            << "BenchmarkJsonLoader invalid-frame preservation test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkJsonLoader invalid-frame preservation test passed.\n";

    /*
     * 保存的 frameCount 必须与 frames 数组长度一致。
     */
    QJsonObject mismatchedCountRoot =
        createValidRootObject();

    QJsonObject mismatchedResult =
        mismatchedCountRoot.value("result").toObject();

    mismatchedResult["frameCount"] = 3;
    mismatchedCountRoot["result"] = mismatchedResult;

    const QString mismatchedCountFilePath =
        temporaryDirectory.filePath("mismatched-count.json");

    if (!writeJsonFile(
            mismatchedCountFilePath,
            mismatchedCountRoot)) {
        std::cerr
            << "BenchmarkJsonLoader mismatched-count setup failed.\n";
        return 1;
    }

    BenchmarkSession mismatchedCountSession;

    if (loader.loadSession(
            mismatchedCountFilePath,
            mismatchedCountSession)) {
        std::cerr
            << "BenchmarkJsonLoader mismatched-count test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkJsonLoader mismatched-count test passed.\n";

    /*
     * 缺少根对象中的 result 区域时，
     * 文件结构不完整，必须拒绝加载。
     */
    QJsonObject missingSectionRoot =
        createValidRootObject();

    missingSectionRoot.remove("result");

    const QString missingSectionFilePath =
        temporaryDirectory.filePath("missing-section.json");

    if (!writeJsonFile(
            missingSectionFilePath,
            missingSectionRoot)) {
        std::cerr
            << "BenchmarkJsonLoader missing-section setup failed.\n";
        return 1;
    }

    BenchmarkSession missingSectionSession;

    if (loader.loadSession(
            missingSectionFilePath,
            missingSectionSession)) {
        std::cerr
            << "BenchmarkJsonLoader missing-section test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkJsonLoader missing-section test passed.\n";

    /*
     * 文件不存在时，Loader 应该返回 false。
     */
    BenchmarkSession missingFileSession;

    if (loader.loadSession(
            temporaryDirectory.filePath("not-found.json"),
            missingFileSession)) {
        std::cerr
            << "BenchmarkJsonLoader missing-file test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkJsonLoader missing-file test passed.\n";

    // 新字段可选，旧文件按已知开关加载；存在时必须严格为布尔值。
    for (const auto& value : {QJsonValue(false), QJsonValue(true), QJsonValue("invalid")}) {
        auto root = createValidRootObject();
        auto metadata = root["session"].toObject();
        metadata["rayTracingKnown"] = value;
        root["session"] = metadata;
        const auto path = temporaryDirectory.filePath("rt-known.json");
        BenchmarkSession output;
        output.gameName = "sentinel";
        if (!writeJsonFile(path, root)) return 1;
        const bool loaded = loader.loadSession(path, output);
        if (value.isBool() ? (!loaded || output.rayTracingKnown != value.toBool())
                           : (loaded || output.gameName != "sentinel")) return 1;
    }
    std::cout << "BenchmarkJsonLoader optional ray-tracing metadata passed.\n";

    // 旧版 Frame Lab 文件仍可导入查看，但必须明确降级为不可直接打榜。
    BenchmarkSession importedLegacy;
    if (!loader.loadExportedSession(validFilePath, importedLegacy)
        || !importedLegacy.importedRecord
        || importedLegacy.dataSource!=BenchmarkDataSource::LegacyUnverified
        || canEnterLeaderboardValidation(importedLegacy)) {
        std::cerr << "BenchmarkJsonLoader legacy-import trust test failed.\n";
        return 1;
    }

    // 新版格式必须带固定产品标识、版本和来源；内部加载可保留原始采集资格。
    auto versionedRoot=createValidRootObject();
    QJsonObject format{
        {"formatId",BenchmarkFormat::FormatId},
        {"producer",BenchmarkFormat::Producer},
        {"schemaVersion",BenchmarkFormat::CurrentSchemaVersion},
        {"clientVersion",BenchmarkFormat::ClientVersion},
        {"analyzerVersion",BenchmarkFormat::AnalyzerVersion},
        {"dataSource","presentmon"},
        {"importedRecord",false}
    };
    versionedRoot["format"]=format;
    versionedRoot["benchmark"]=QJsonObject{
        {"protocolId",BenchmarkProtocol::ProtocolId},
        {"protocolVersion",BenchmarkProtocol::CurrentProtocolVersion},
        {"scoreVersion",BenchmarkProtocol::CurrentScoreVersion},
        {"durationMs",30.0},
        {"score",6000},
        {"leaderboardCandidate",false}
    };
    const auto versionedPath=temporaryDirectory.filePath("versioned-session.json");
    if (!writeJsonFile(versionedPath,versionedRoot)) return 1;
    BenchmarkSession internalSession;
    BenchmarkSession importedSession;
    if (!loader.loadSession(versionedPath,internalSession)
        || !canEnterLeaderboardValidation(internalSession)
        || internalSession.protocolId!=BenchmarkProtocol::ProtocolId
        || !loader.loadExportedSession(versionedPath,importedSession)
        || !importedSession.importedRecord
        || canEnterLeaderboardValidation(importedSession)) {
        std::cerr << "BenchmarkJsonLoader versioned trust test failed.\n";
        return 1;
    }

    // 协议升级后旧 Schema v3 文件仍需可读；旧候选标记不再可信，加载后按当前规则降级。
    auto previousProtocolRoot=versionedRoot;
    auto previousBenchmark=previousProtocolRoot["benchmark"].toObject();
    previousBenchmark["protocolVersion"]=BenchmarkProtocol::CurrentProtocolVersion-1;
    previousBenchmark["leaderboardCandidate"]=true;
    previousProtocolRoot["benchmark"]=previousBenchmark;
    const auto previousProtocolPath=temporaryDirectory.filePath("previous-protocol.json");
    BenchmarkSession previousProtocolSession;
    if(!writeJsonFile(previousProtocolPath,previousProtocolRoot)
        || !loader.loadSession(previousProtocolPath,previousProtocolSession)
        || BenchmarkProtocol::evaluate(previousProtocolSession).candidate
        || BenchmarkProtocol::evaluate(previousProtocolSession).score!=6000) {
        std::cerr << "BenchmarkJsonLoader previous protocol compatibility test failed.\n";
        return 1;
    }

    // 即使原记录本来就因时长不足而不可打榜，修改保存指标也必须被原始帧重算发现。
    auto tamperedResultRoot=versionedRoot;
    auto tamperedResult=tamperedResultRoot["result"].toObject();
    tamperedResult["averageFps"]=1234.0;
    tamperedResultRoot["result"]=tamperedResult;
    const auto tamperedResultPath=temporaryDirectory.filePath("tampered-result.json");
    BenchmarkSession tamperedOutput; tamperedOutput.gameName="sentinel";
    if(!writeJsonFile(tamperedResultPath,tamperedResultRoot)
        || loader.loadSession(tamperedResultPath,tamperedOutput)
        || tamperedOutput.gameName!="sentinel") {
        std::cerr << "BenchmarkJsonLoader raw-frame recalculation test failed.\n";
        return 1;
    }

    auto tamperedScoreRoot=versionedRoot;
    auto tamperedBenchmark=tamperedScoreRoot["benchmark"].toObject();
    tamperedBenchmark["score"]=999999;
    tamperedScoreRoot["benchmark"]=tamperedBenchmark;
    const auto tamperedScorePath=temporaryDirectory.filePath("tampered-score.json");
    if(!writeJsonFile(tamperedScorePath,tamperedScoreRoot)
        || loader.loadSession(tamperedScorePath,tamperedOutput)) {
        std::cerr << "BenchmarkJsonLoader score recalculation test failed.\n";
        return 1;
    }

    // 伪造产品标识和程序尚不理解的未来结构都必须拒绝，并保留原输出。
    for (const auto& mutation : {QStringLiteral("foreign"),QStringLiteral("future")}) {
        auto rejectedRoot=versionedRoot;
        auto rejectedFormat=rejectedRoot["format"].toObject();
        if (mutation=="foreign") rejectedFormat["formatId"]="other-product";
        else rejectedFormat["schemaVersion"]=BenchmarkFormat::CurrentSchemaVersion+1;
        rejectedRoot["format"]=rejectedFormat;
        const auto rejectedPath=temporaryDirectory.filePath(mutation+".json");
        if (!writeJsonFile(rejectedPath,rejectedRoot)) return 1;
        BenchmarkSession unchanged; unchanged.gameName="sentinel";
        if (loader.loadSession(rejectedPath,unchanged) || unchanged.gameName!="sentinel") {
            std::cerr << "BenchmarkJsonLoader foreign/future rejection failed.\n";
            return 1;
        }
    }
    std::cout << "BenchmarkJsonLoader provenance boundary tests passed.\n";
    return 0;
}
