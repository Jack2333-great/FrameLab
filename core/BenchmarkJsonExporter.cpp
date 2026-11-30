#include "BenchmarkJsonExporter.h"

#include <QByteArray>
#include <QFile>
#include <QSaveFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "BenchmarkProtocol.h"
#include "BenchmarkEnvironmentSnapshot.h"
#include "FrameValidation.h"

QByteArray BenchmarkJsonExporter::serialize(const BenchmarkSession& session) const
{
    QJsonObject formatObject;
    formatObject["formatId"]=BenchmarkFormat::FormatId;
    formatObject["producer"]=BenchmarkFormat::Producer;
    formatObject["schemaVersion"]=BenchmarkFormat::CurrentSchemaVersion;
    formatObject["clientVersion"]=session.clientVersion.isEmpty()?BenchmarkFormat::ClientVersion:session.clientVersion;
    formatObject["analyzerVersion"]=session.analyzerVersion.isEmpty()?BenchmarkFormat::AnalyzerVersion:session.analyzerVersion;
    formatObject["dataSource"]=benchmarkDataSourceKey(session.dataSource);
    formatObject["importedRecord"]=session.importedRecord;
    if(session.captureWallDurationMs>=0.0){
        formatObject["captureWallDurationMs"]=session.captureWallDurationMs;
        formatObject["maximumFrameGapMs"]=session.maximumFrameGapMs;
    }
    const BenchmarkEvaluation evaluation=BenchmarkProtocol::evaluate(session);
    QJsonObject benchmarkObject;
    benchmarkObject["protocolId"]=session.protocolId;
    benchmarkObject["protocolVersion"]=session.protocolVersion;
    benchmarkObject["scoreVersion"]=session.scoreVersion;
    benchmarkObject["durationMs"]=evaluation.durationMs;
    benchmarkObject["score"]=evaluation.score;
    benchmarkObject["leaderboardCandidate"]=evaluation.candidate;
    /*
     * sessionObject 保存游戏、画质、
     * 硬件和测试时间等会话信息。
     */

    QJsonObject sessionObject;

    sessionObject["gameName"] = session.gameName;
    sessionObject["resolution"] = session.resolution;
    sessionObject["graphicsPreset"] = session.graphicsPreset;
    sessionObject["rayTracingEnabled"] =
        session.rayTracingEnabled;
    sessionObject["rayTracingKnown"] = session.rayTracingKnown;
    sessionObject["rayTracingPreset"] =
        session.rayTracingPreset;
    sessionObject["upscalingMethod"] =
        session.upscalingMethod;
    sessionObject["upscalingQualityMode"] =
        session.upscalingQualityMode;
    sessionObject["cpuName"] = session.cpuName;
    sessionObject["gpuName"] = session.gpuName;
    if(!session.environmentSnapshot.isEmpty())
        sessionObject["environmentSnapshot"]=BenchmarkEnvironmentSnapshot::json(session.environmentSnapshot);
    if (!session.savedGameSettings.isEmpty()) {
        QJsonObject settings;
        for (auto it=session.savedGameSettings.cbegin();it!=session.savedGameSettings.cend();++it)
            settings[it.key()]=it.value();
        sessionObject["savedGameSettings"]=settings;
    }

    /*
     * ISO 8601 是适合保存和重新读取的
     * 标准日期时间格式。
     */

    sessionObject["testTime"] =
        session.testTime.toString(Qt::ISODateWithMs);

    /*
     * resultObject 保存分析得到的所有指标。
     */

    QJsonObject resultObject;

    resultObject["frameCount"] = session.result.frameCount;
    resultObject["averageFrameTimeMs"] =
        session.result.averageFrameTimeMs;
    resultObject["averageFps"] =
        session.result.averageFps;
    resultObject["minFps"] =
        session.result.minFps;
    resultObject["maxFps"] =
        session.result.maxFps;
    resultObject["onePercentLowFps"] =
        session.result.onePercentLowFps;
    resultObject["zeroPointOnePercentLowFps"] =
        session.result.zeroPointOnePercentLowFps;
    resultObject["p95FrameTimeMs"] =
        session.result.p95FrameTimeMs;
    resultObject["p99FrameTimeMs"] =
        session.result.p99FrameTimeMs;

    /*
     * framesArray 保存测试期间的所有原始帧。
     */

    QJsonArray framesArray;
    for (const FrameData& frame : session.frames) {
        QJsonObject frameObject;

        frameObject["frameIndex"] = frame.frameIndex;
        frameObject["frameTimeMs"] = frame.frameTimeMs;

        framesArray.append(frameObject);
    }

    /*
     * 最外层增加 format 区域，用于识别 Frame Lab 文件及算法来源。
     *
     * session：测试环境
     * result：分析结果
     * frames：全部原始帧
     */
    QJsonObject rootObject;

    rootObject["format"] = formatObject;
    rootObject["benchmark"] = benchmarkObject;
    rootObject["session"] = sessionObject;
    rootObject["result"] = resultObject;
    rootObject["frames"] = framesArray;
    // 可选附件保持旧文件兼容；硬件缺值保存为 null，绝不补成零。
    if(!session.hardwareSeries.empty() || session.hardwareSamplesTruncated)
        rootObject["hardware"]=BenchmarkHardware::serialize(session.hardwareSeries,session.hardwareSamplesTruncated);
    if (!session.displayFrames.empty() || session.displaySamplesTruncated) {
        const auto latencyValue = [](double ms) {
            return DisplayFrameLimits::usableLatency(ms) ? QJsonValue(ms) : QJsonValue(QJsonValue::Null);
        };
        QJsonArray samples, latencies;
        for (const auto& frame : session.displayFrames) {
            const auto pc = latencyValue(frame.pcLatencyMs), present = latencyValue(frame.presentLatencyMs);
            if (!pc.isNull() || !present.isNull()) latencies.append(QJsonArray{samples.size(), pc, present});
            samples.append(QJsonArray{frame.timeMs, frame.generated});
        }
        QJsonObject display{{"version",1},{"truncated",session.displaySamplesTruncated},{"samples",samples}};
        // 延迟以显示帧序号作为可选附件，旧客户端可以继续读取显示帧本身。
        if (!latencies.isEmpty()) display["latency"] = latencies;
        rootObject["displayFrames"] = display;
    }

    /*
     * Indented 会生成带缩进和换行的 JSON，
     * 更方便人工查看和调试。
     */

    const QJsonDocument document(rootObject);
    QByteArray jsonData = document.toJson(QJsonDocument::Indented);
    // 长时间记录里显示帧与延迟附录的缩进可能超过导入预算，保留数据并改用紧凑编码。
    if (jsonData.size() > FrameValidation::MaximumJsonBytes) jsonData = document.toJson(QJsonDocument::Compact);
    return jsonData;
}

bool BenchmarkJsonExporter::exportSession(const BenchmarkSession& session, const QString& filePath) const
{
    const QByteArray jsonData = serialize(session);
    // 临时文件完整写入后再替换旧文件；禁止退化为直接覆盖。
    QSaveFile file(filePath);
    file.setDirectWriteFallback(false);
    if(!file.open(
            QIODevice::WriteOnly
            // 若有旧文件，commit 成功后再替换旧文件
            )){
        return false;
    }

    const qint64 expectedBytes = static_cast<qint64>(jsonData.size());

    const qint64 writtenBytes =
        file.write(jsonData);

    /*
    * 写入数量不完整或刷新失败时，
    * 都不能认为保存成功。
    */
        if (writtenBytes != expectedBytes) {
        return false;
    }

    return file.error() == QFileDevice::NoError && file.commit();

}
