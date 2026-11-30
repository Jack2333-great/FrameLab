#include "BenchmarkCsvExporter.h"

#include <QFile>
#include <QSaveFile>
#include <QIODevice>
#include <QStringConverter>
#include <QTextStream>
#include "BenchmarkProtocol.h"

bool BenchmarkCsvExporter::exportSession(
    const BenchmarkSession& session,
    const QString& filePath
    ) const
{
    QSaveFile file(filePath);
    // 不在写入失败时破坏用户已有的 CSV。
    file.setDirectWriteFallback(false);
    /*
     * WriteOnly：
     * 以写入模式打开文件。
     *
     * Text：
     * 以文本文件方式写入。
     *
     * Truncate：
     * 清空本次临时文件；原文件只在 commit 成功后才会被替换。
     */
    if(!file.open(
            QIODevice::WriteOnly
            | QIODevice::Text
            | QIODevice::Truncate)){
        return false;
    }

    QTextStream stream(&file);
    /*
     * CSV 使用 UTF-8 编码。
     *
     * 添加 UTF-8 BOM 可以提高中文 Windows
     * 和 Excel 对中文内容的识别能力。
     */
    stream.setEncoding(QStringConverter::Utf8);
    stream.setGenerateByteOrderMark(true);

    /*
     * 所有记录统一使用三列：
     *
     * Record Type：记录类型
     * Field：字段名或帧序号
     * Value：字段值或帧时间
     */
    stream << "Record Type,Field,Value\n";
    // CSV 同样明确标注来源；它只用于查看/分析，不作为可重新导入的正式会话格式。
    stream << "Format,Format ID," << escapeCsvField(BenchmarkFormat::FormatId) << '\n';
    stream << "Format,Schema Version," << BenchmarkFormat::CurrentSchemaVersion << '\n';
    stream << "Format,Client Version,"
           << escapeCsvField(session.clientVersion.isEmpty()?BenchmarkFormat::ClientVersion:session.clientVersion) << '\n';
    stream << "Format,Analyzer Version,"
           << escapeCsvField(session.analyzerVersion.isEmpty()?BenchmarkFormat::AnalyzerVersion:session.analyzerVersion) << '\n';
    stream << "Format,Data Source," << escapeCsvField(benchmarkDataSourceKey(session.dataSource)) << '\n';
    stream << "Format,Trust," << escapeCsvField(benchmarkTrustLabel(session.dataSource,session.importedRecord)) << '\n';
    const BenchmarkEvaluation evaluation=BenchmarkProtocol::evaluate(session);
    stream << "Benchmark,Protocol ID," << escapeCsvField(session.protocolId) << '\n';
    stream << "Benchmark,Protocol Version," << session.protocolVersion << '\n';
    stream << "Benchmark,Score Version," << session.scoreVersion << '\n';
    stream << "Benchmark,Duration Ms," << QString::number(evaluation.durationMs,'g',15) << '\n';
    stream << "Benchmark,Score," << evaluation.score << '\n';
    stream << "Benchmark,Standard Sample Candidate," << (evaluation.candidate?"true":"false") << '\n';
    stream << "Benchmark,Validation," << escapeCsvField(
        evaluation.candidate?QStringLiteral("符合客户端候选规则"):evaluation.issues.join("；")) << '\n';
    // 测试会话信息。
    {
    stream << "Session,Game Name,"
           << escapeCsvField(session.gameName) << '\n';

    stream << "Session,Resolution,"
           << escapeCsvField(session.resolution) << '\n';

    stream << "Session,Graphics Preset,"
           << escapeCsvField(session.graphicsPreset) << '\n';

    stream << "Session,Ray Tracing Enabled,"
           << (!session.rayTracingKnown ? "Unknown" : session.rayTracingEnabled ? "true" : "false") << '\n';

    stream << "Session,Ray Tracing Preset,"
           << escapeCsvField(session.rayTracingPreset) << '\n';

    stream << "Session,Upscaling Method,"
           << escapeCsvField(session.upscalingMethod) << '\n';

    stream << "Session,Upscaling Quality Mode,"
           << escapeCsvField(session.upscalingQualityMode) << '\n';

    stream << "Hardware,CPU,"
           << escapeCsvField(session.cpuName) << '\n';

    stream << "Hardware,GPU,"
           << escapeCsvField(session.gpuName) << '\n';

    stream << "Session,Test Time,"
           << escapeCsvField(
                  session.testTime.toString("yyyy-MM-dd HH:mm:ss"))
           << '\n';
    }
    // Benchmark分析结果。
    {
    stream << "Result,Frame Count,"
           << session.result.frameCount << '\n';

    stream << "Result,Average Frame Time Ms,"
           << QString::number(
                  session.result.averageFrameTimeMs, 'g', 15)
           << '\n';

    stream << "Result,Average FPS,"
           << QString::number(
                  session.result.averageFps, 'g', 15)
           << '\n';

    stream << "Result,Minimum FPS,"
           << QString::number(
                  session.result.minFps, 'g', 15)
           << '\n';

    stream << "Result,Maximum FPS,"
           << QString::number(
                  session.result.maxFps, 'g', 15)
           << '\n';

    stream << "Result,1 Percent Low FPS,"
           << QString::number(
                  session.result.onePercentLowFps, 'g', 15)
           << '\n';

    stream << "Result,0.1 Percent Low FPS,"
           << QString::number(
                  session.result.zeroPointOnePercentLowFps, 'g', 15)
           << '\n';

    stream << "Result,P95 Frame Time Ms,"
           << QString::number(
                  session.result.p95FrameTimeMs, 'g', 15)
           << '\n';

    stream << "Result,P99 Frame Time Ms,"
           << QString::number(
                  session.result.p99FrameTimeMs, 'g', 15)
           << '\n';
    }
    /*
     * 每一帧也使用三列：
     *
     * Record Type = Frame
     * Field = frameIndex
     * Value = frameTimeMs
     */
    for (const FrameData& frame : session.frames) {
        stream << "Frame,"
               << QString::number(frame.frameIndex, 'g', 15)
               << ','
               << QString::number(frame.frameTimeMs, 'g', 15)
               << '\n';
    }
    /*
     * 把 QTextStream 缓冲区中的内容立即写入文件。
     */
    stream.flush();

    /*
     * 同时检查文本流和文件本身是否发生写入错误。
     */
    return stream.status() == QTextStream::Ok
           && file.error() == QFileDevice::NoError && file.commit();
}

QString BenchmarkCsvExporter::escapeCsvField(const QString& value)
{
    QString escapedValue = value;
     /*
     * CSV 中的双引号需要写成两个双引号。
     *
     * 例如：
     * RTX "Test"
     *
     * 会变成：
     * "RTX ""Test"""
     */
        escapedValue.replace("\"", "\"\"");
    /*
     * 所有文本字段统一加双引号。
     * 这样即使内容包含逗号或换行，也不会破坏列结构。
     */
        return QStringLiteral("\"")
               + escapedValue
               + QStringLiteral("\"");
}
