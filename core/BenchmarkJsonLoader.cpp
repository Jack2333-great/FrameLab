#include "BenchmarkJsonLoader.h"

#include <cmath>
#include <algorithm>
#include <utility>
#include <limits>
#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include "BenchmarkProtocol.h"
#include "FrameValidation.h"
#include "BenchmarkEnvironmentSnapshot.h"

bool BenchmarkJsonLoader::loadSession(
    const QString& filePath,
    BenchmarkSession& session)const{

    /*
     * 以只读方式打开 JSON 文件。
     */
    QFile file(filePath);
    if(!file.open(QIODevice::ReadOnly)){
        return false;
    }

    // 读取前检查长度，读取时仍有界，防止文件在检查后增长。
    if (file.size() > FrameValidation::MaximumJsonBytes) return false;
    const QByteArray jsonData = file.read(FrameValidation::MaximumJsonBytes + 1);
    if (jsonData.size() > FrameValidation::MaximumJsonBytes || !file.atEnd()) return false;

    /*
     * 即使文件成功打开，读取过程中
     * 仍然可能出现错误。
     */
    if(file.error()!=QFileDevice::NoError){
        return false;
    }
    return parse(jsonData, session);
}

bool BenchmarkJsonLoader::loadExportedSession(const QString& filePath,BenchmarkSession& session) const
{
    BenchmarkSession loaded;
    if(!loadSession(filePath,loaded))return false;
    // 导入来源不能直接变成排行榜成绩，即使文件原本来自一次真实 PresentMon 测试。
    loaded.importedRecord=true;
    session=std::move(loaded);
    return true;
}

bool BenchmarkJsonLoader::parse(const QByteArray& jsonData, BenchmarkSession& session) const
{
    if (jsonData.size() > FrameValidation::MaximumJsonBytes) return false;

    /*
     * 将文本解析为 JSON 文档。
     *
     * parseError 会保存具体的语法错误信息。
     */
     QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(
        jsonData,
        &parseError);

    if(parseError.error != QJsonParseError::NoError
        || !document.isObject()){
        return false;
    }

    const QJsonObject rootObject = document.object();

    // 元数据不是任意大小的文本附件；限制每个文本字段，避免巨型名称进入历史和界面。
    for (const QString& section : {QStringLiteral("format"), QStringLiteral("benchmark"),
                                  QStringLiteral("session"), QStringLiteral("result")}) {
        const auto object = rootObject.value(section).toObject();
        for (auto it = object.constBegin(); it != object.constEnd(); ++it)
            if (it.value().isString() && it.value().toString().size() > 4096) return false;
    }

    BenchmarkSession loadedSession;
    int schemaVersion=0;
    double storedDurationMs=0.0;
    int storedScore=0;
    bool storedCandidate=false;
    bool hasBenchmarkMetadata=false;
    if(rootObject.contains("format")) {
        if(!rootObject.value("format").isObject())return false;
        const auto format=rootObject.value("format").toObject();
        if(!format.value("formatId").isString() || format.value("formatId").toString()!=BenchmarkFormat::FormatId
            || !format.value("producer").isString() || format.value("producer").toString()!=BenchmarkFormat::Producer
            || !format.value("schemaVersion").isDouble() || !format.value("clientVersion").isString()
            || !format.value("analyzerVersion").isString() || !format.value("dataSource").isString()
            || !format.value("importedRecord").isBool()) return false;
        const double version=format.value("schemaVersion").toDouble();
        if(!std::isfinite(version) || std::floor(version)!=version || version<1
            || version>BenchmarkFormat::CurrentSchemaVersion) return false;
        BenchmarkDataSource source;
        if(!parseBenchmarkDataSource(format.value("dataSource").toString(),source))return false;
        loadedSession.dataSource=source;
        schemaVersion=static_cast<int>(version);
        loadedSession.formatVersion=schemaVersion;
        loadedSession.clientVersion=format.value("clientVersion").toString();
        loadedSession.analyzerVersion=format.value("analyzerVersion").toString();
        loadedSession.importedRecord=format.value("importedRecord").toBool();
        if(format.contains("captureWallDurationMs")){
            const auto wall=format.value("captureWallDurationMs"),gap=format.value("maximumFrameGapMs");
            if(!wall.isDouble() || !gap.isDouble() || !std::isfinite(wall.toDouble())
                || !std::isfinite(gap.toDouble()) || wall.toDouble()<0 || gap.toDouble()<0)return false;
            loadedSession.captureWallDurationMs=wall.toDouble();
            loadedSession.maximumFrameGapMs=gap.toDouble();
        }
    }
    // 没有 format 的严格旧结构仅作为旧版未验证记录兼容，永远不能直接打榜。

    if(rootObject.contains("benchmark")) {
        if(!rootObject.value("benchmark").isObject())return false;
        const auto benchmark=rootObject.value("benchmark").toObject();
        if(!benchmark.value("protocolId").isString()
            || !benchmark.value("protocolVersion").isDouble()
            || !benchmark.value("scoreVersion").isDouble()
            || !benchmark.value("durationMs").isDouble()
            || !benchmark.value("score").isDouble()
            || !benchmark.value("leaderboardCandidate").isBool())return false;
        const double protocolVersion=benchmark.value("protocolVersion").toDouble();
        const double scoreVersion=benchmark.value("scoreVersion").toDouble();
        const double score=benchmark.value("score").toDouble();
        storedDurationMs=benchmark.value("durationMs").toDouble();
        if(!std::isfinite(protocolVersion) || std::floor(protocolVersion)!=protocolVersion || protocolVersion<0
            || !std::isfinite(scoreVersion) || std::floor(scoreVersion)!=scoreVersion || scoreVersion<0
            || !std::isfinite(storedDurationMs) || storedDurationMs<0
            || !std::isfinite(score) || std::floor(score)!=score || score<0
            || protocolVersion>std::numeric_limits<int>::max()
            || scoreVersion>std::numeric_limits<int>::max() || score>std::numeric_limits<int>::max())return false;
        loadedSession.protocolId=benchmark.value("protocolId").toString();
        loadedSession.protocolVersion=static_cast<int>(protocolVersion);
        loadedSession.scoreVersion=static_cast<int>(scoreVersion);
        storedScore=static_cast<int>(score);
        storedCandidate=benchmark.value("leaderboardCandidate").toBool();
        hasBenchmarkMetadata=true;
    } else if(schemaVersion>=3) {
        return false;
    }

    /*
     * 导出器规定根对象必须包含：
     *
     * session：测试环境
     * result：分析结果
     * frames：全部帧数据
     */
    if (!rootObject.value("session").isObject()
        || !rootObject.value("result").isObject()
        || !rootObject.value("frames").isArray()) {
        return false;
    }

    const QJsonObject sessionObject =
        rootObject.value("session").toObject();

    const QJsonObject resultObject =
        rootObject.value("result").toObject();

    const QJsonArray framesArray =
        rootObject.value("frames").toArray();

    /*
     * 必须先验证字段类型。
     *
     * QJsonValue::toString()、toBool() 和 toDouble()
     * 遇到错误类型时会返回默认值，因此不能只进行转换。
     */
    if (!sessionObject.value("gameName").isString()
        || !sessionObject.value("resolution").isString()
        || !sessionObject.value("graphicsPreset").isString()
        || !sessionObject.value("rayTracingEnabled").isBool()
        || !sessionObject.value("rayTracingPreset").isString()
        || !sessionObject.value("upscalingMethod").isString()
        || !sessionObject.value("upscalingQualityMode").isString()
        || !sessionObject.value("cpuName").isString()
        || !sessionObject.value("gpuName").isString()
        || !sessionObject.value("testTime").isString()) {
        return false;
    }

    if (!resultObject.value("frameCount").isDouble()
        || !resultObject.value("averageFrameTimeMs").isDouble()
        || !resultObject.value("averageFps").isDouble()
        || !resultObject.value("minFps").isDouble()
        || !resultObject.value("maxFps").isDouble()
        || !resultObject.value("onePercentLowFps").isDouble()
        || !resultObject
                .value("zeroPointOnePercentLowFps")
                .isDouble()
        || !resultObject.value("p95FrameTimeMs").isDouble()
        || !resultObject.value("p99FrameTimeMs").isDouble()) {
        return false;
    }

    /*
     * 先把数据写入临时对象。
     *
     * 只有整个文件都验证成功后，
     * 才覆盖调用者传入的 session。
     * 这样加载失败不会破坏原有数据。
     */

    // 新字段可选：旧文件的布尔值表示明确开启/关闭，保持向后兼容。
    if (sessionObject.contains("rayTracingKnown")) {
        if (!sessionObject.value("rayTracingKnown").isBool()) return false;
        loadedSession.rayTracingKnown = sessionObject.value("rayTracingKnown").toBool();
    }

    loadedSession.gameName =
        sessionObject.value("gameName").toString();

    loadedSession.resolution =
        sessionObject.value("resolution").toString();

    loadedSession.graphicsPreset =
        sessionObject.value("graphicsPreset").toString();

    loadedSession.rayTracingEnabled =
        sessionObject.value("rayTracingEnabled").toBool();

    loadedSession.rayTracingPreset =
        sessionObject.value("rayTracingPreset").toString();

    loadedSession.upscalingMethod =
        sessionObject.value("upscalingMethod").toString();

    loadedSession.upscalingQualityMode =
        sessionObject.value("upscalingQualityMode").toString();

    loadedSession.cpuName =
        sessionObject.value("cpuName").toString();

    loadedSession.gpuName =
        sessionObject.value("gpuName").toString();
    if(sessionObject.contains("environmentSnapshot")
        && !BenchmarkEnvironmentSnapshot::decode(sessionObject["environmentSnapshot"],loadedSession.environmentSnapshot))return false;
    // 可选有界附件兼容旧JSON；失败仍不修改调用者的完整会话。
    if (sessionObject.contains("savedGameSettings")) {
        if (!sessionObject.value("savedGameSettings").isObject()) return false;
        const auto settings=sessionObject.value("savedGameSettings").toObject();
        if (settings.size()>512) return false;
        for (auto it=settings.begin();it!=settings.end();++it) {
            if (it.key().isEmpty() || it.key().size()>240 || !it.value().isString()
                || it.value().toString().size()>512) return false;
            loadedSession.savedGameSettings[it.key()]=it.value().toString();
        }
    }

    /*
     * 导出时使用 Qt::ISODateWithMs，
     * 加载时必须使用相同格式。
     */

    loadedSession.testTime =
        QDateTime::fromString(
            sessionObject.value("testTime").toString(),
            Qt::ISODateWithMs
        );

    if(!loadedSession.testTime.isValid()){
        return false;
    }

    /*
     * 读取并验证全部原始帧。
     */
    if (framesArray.size() > FrameValidation::MaximumFrames) return false;
    double durationMs = 0.0;
    loadedSession.frames.reserve(
        framesArray.size());

    for(const QJsonValue& frameValue:framesArray){
        if(!frameValue.isObject()){
            return false;
        }
        const QJsonObject frameObject = frameValue.toObject();

        if (!frameObject.value("frameIndex").isDouble()
            || !frameObject.value("frameTimeMs").isDouble()) {
            return false;
        }

        FrameData frame;
        frame.frameIndex =
            frameObject.value("frameIndex").toDouble();

        frame.frameTimeMs =
            frameObject.value("frameTimeMs").toDouble();

        /*
         * 加载后的帧必须继续满足项目现有规则：
         * 帧序号有限，帧时间有限且大于零。
         */

        if (!std::isfinite(frame.frameIndex)
            || !FrameValidation::usableTime(frame.frameTimeMs)
            || !std::isfinite(durationMs + frame.frameTimeMs)) {
            return false;
        }

        durationMs += frame.frameTimeMs;
        loadedSession.frames.push_back(frame);
    }

    /*
     * 读取保存的分析结果。
     */
    const double storedFrameCount =
        resultObject.value("frameCount").toDouble();

    /*
     * 帧数必须是 int 能表示的非负整数。
     */
    if (!std::isfinite(storedFrameCount)
        || storedFrameCount < 0.0 //非负
        || std::floor(storedFrameCount) != storedFrameCount//整数
        || storedFrameCount
               > static_cast<double>(
                   std::numeric_limits<int>::max()//不超过int
                   )) {
        return false;
    }

    loadedSession.result.frameCount =
        static_cast<int>(storedFrameCount);

    loadedSession.result.averageFrameTimeMs =
        resultObject.value("averageFrameTimeMs").toDouble();

    loadedSession.result.averageFps =
        resultObject.value("averageFps").toDouble();

    loadedSession.result.minFps =
        resultObject.value("minFps").toDouble();

    loadedSession.result.maxFps =
        resultObject.value("maxFps").toDouble();

    loadedSession.result.onePercentLowFps =
        resultObject.value("onePercentLowFps").toDouble();

    loadedSession.result.zeroPointOnePercentLowFps =
        resultObject
            .value("zeroPointOnePercentLowFps")
            .toDouble();

    loadedSession.result.p95FrameTimeMs =
        resultObject.value("p95FrameTimeMs").toDouble();

    loadedSession.result.p99FrameTimeMs =
        resultObject.value("p99FrameTimeMs").toDouble();

    /*
     * 由有效帧时间计算出的性能指标
     * 必须是有限且非负的数值。
     */
    const auto isValidResultValue =
        [](double value) {
            return std::isfinite(value)
            && value >= 0.0;
        };

    if (!isValidResultValue(
            loadedSession.result.averageFrameTimeMs)
        || !isValidResultValue(
            loadedSession.result.averageFps)
        || !isValidResultValue(
            loadedSession.result.minFps)
        || !isValidResultValue(
            loadedSession.result.maxFps)
        || !isValidResultValue(
            loadedSession.result.onePercentLowFps)
        || !isValidResultValue(
            loadedSession.result.zeroPointOnePercentLowFps)
        || !isValidResultValue(
            loadedSession.result.p95FrameTimeMs)
        || !isValidResultValue(
            loadedSession.result.p99FrameTimeMs)) {
        return false;
    }

    /*
     * 保存的结果帧数必须与实际帧数组一致。
     */

    if (loadedSession.result.frameCount
        != static_cast<int>(loadedSession.frames.size())) {
        return false;
    }

    // 新格式中的时长、分数和候选状态必须能由原始帧与元数据重新得到。
    if(hasBenchmarkMetadata) {
        const BenchmarkEvaluation evaluation=BenchmarkProtocol::evaluate(loadedSession);
        const double scale=std::max({1.0,std::abs(storedDurationMs),std::abs(evaluation.durationMs)});
        const bool currentEligibilityRules=loadedSession.protocolId==BenchmarkProtocol::ProtocolId
            && loadedSession.protocolVersion==BenchmarkProtocol::CurrentProtocolVersion
            && loadedSession.scoreVersion==BenchmarkProtocol::CurrentScoreVersion;
        if(!evaluation.resultMatchesFrames
            || std::abs(storedDurationMs-evaluation.durationMs)>scale*1e-9
            || storedScore!=evaluation.score
            || (currentEligibilityRules && storedCandidate!=evaluation.candidate))return false;
    }

    /*
     * 所有步骤都成功后才更新输出参数。
     *
     * std::move 可以把临时 Session 中的
     * vector 数据转移给最终对象，避免额外复制。
     */

    if(rootObject.contains("hardware") && !BenchmarkHardware::parse(rootObject.value("hardware"),
        loadedSession.hardwareSeries,loadedSession.hardwareSamplesTruncated))return false;
    if (rootObject.contains("displayFrames")) {
        const auto display = rootObject.value("displayFrames").toObject();
        if (display.value("version") != QJsonValue(1) || !display.value("truncated").isBool()
            || !display.value("samples").isArray()) return false;
        const auto samples = display.value("samples").toArray();
        if (samples.size() > qint64(DisplayFrameLimits::MaximumSamples)) return false;
        double previousMs = -1.0;
        loadedSession.displayFrames.reserve(samples.size());
        for (const auto& value : samples) {
            const auto sample = value.toArray();
            if (sample.size() != 2 || !sample[0].isDouble() || !sample[1].isBool()) return false;
            const double timeMs = sample[0].toDouble();
            if (!std::isfinite(timeMs) || timeMs < 0 || timeMs <= previousMs || timeMs > DisplayFrameLimits::MaximumTimeMs)
                return false;
            if (previousMs >= 0 && !FrameValidation::usableTime(timeMs - previousMs)) return false;
            loadedSession.displayFrames.push_back({timeMs, sample[1].toBool()});
            previousMs = timeMs;
        }
        const auto latency = display.value("latency");
        if (!latency.isUndefined()) {
            if (!latency.isArray() || latency.toArray().size() > samples.size()) return false;
            int previousIndex = -1;
            for (const auto& value : latency.toArray()) {
                const auto entry = value.toArray();
                if (entry.size() != 3) return false;
                const int index = entry[0].toInt(-1);
                if (index <= previousIndex || index >= samples.size()) return false;
                const auto pc = entry[1], present = entry[2];
                if ((!pc.isNull() && !DisplayFrameLimits::usableLatency(pc.toDouble()))
                    || (!present.isNull() && !DisplayFrameLimits::usableLatency(present.toDouble()))) return false;
                auto& frame = loadedSession.displayFrames[index];
                frame.pcLatencyMs = pc.toDouble(-1.0);
                frame.presentLatencyMs = present.toDouble(-1.0);
                previousIndex = index;
            }
        }
        loadedSession.displaySamplesTruncated = display.value("truncated").toBool();
    }
    session = std::move(loadedSession);

    return true;
}
