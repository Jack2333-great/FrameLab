#include "core/BenchmarkCsvExporter.h"
#include "core/BenchmarkProtocol.h"

#include <iostream>

#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QTemporaryDir>
#include <QTime>

BenchmarkSession createCsvTestSession()
{
    BenchmarkSession session;
    session.dataSource = BenchmarkDataSource::PresentMon;
    session.formatVersion = BenchmarkFormat::CurrentSchemaVersion;
    session.clientVersion = BenchmarkFormat::ClientVersion;
    session.analyzerVersion = BenchmarkFormat::AnalyzerVersion;
    BenchmarkProtocol::stampCurrent(session);
    session.gameName = QStringLiteral("测试,\"游戏\"\n第二行");
    session.resolution = QStringLiteral("2560x1440");
    session.graphicsPreset = QStringLiteral("Ultra");
    session.rayTracingEnabled = true;
    session.rayTracingPreset = QStringLiteral("High");
    session.upscalingMethod = QStringLiteral("DLSS");
    session.upscalingQualityMode = QStringLiteral("Quality");
    session.cpuName = QStringLiteral("测试 CPU");
    session.gpuName = QStringLiteral("测试 GPU");
    session.testTime = QDateTime(
        QDate(2026, 8, 8),
        QTime(12, 34, 56, 789));

    session.frames = {
        {1.0, 10.0},
        {2.0, 20.0}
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
            << "BenchmarkCsvExporter temporary-directory setup failed.\n";
        return 1;
    }

    const QString filePath =
        temporaryDirectory.filePath("benchmark.csv");

    /*
     * 先写入旧内容，用来确认导出时会覆盖原文件。
     */
    QFile oldFile(filePath);

    if (!oldFile.open(
            QIODevice::WriteOnly
            | QIODevice::Truncate)
        || oldFile.write("OLD CONTENT") < 0) {
        std::cerr
            << "BenchmarkCsvExporter overwrite setup failed.\n";
        return 1;
    }

    oldFile.close();

    BenchmarkCsvExporter exporter;

    if (!exporter.exportSession(
            createCsvTestSession(),
            filePath)) {
        std::cerr
            << "BenchmarkCsvExporter valid export failed.\n";
        return 1;
    }

    QFile exportedFile(filePath);

    if (!exportedFile.open(QIODevice::ReadOnly)) {
        std::cerr
            << "BenchmarkCsvExporter result read failed.\n";
        return 1;
    }

    const QByteArray exportedBytes =
        exportedFile.readAll();

    const QByteArray utf8Bom("\xEF\xBB\xBF", 3);

    if (!exportedBytes.startsWith(utf8Bom)) {
        std::cerr
            << "BenchmarkCsvExporter UTF-8 BOM test failed.\n";
        return 1;
    }

    QString content =
        QString::fromUtf8(exportedBytes.mid(3));

    // QTextStream 在 Windows 上写入 CRLF，在其他平台通常写入 LF。
    // 测试先统一换行符，只比较 CSV 的实际内容，避免平台差异造成误报。
    content.replace("\r\n", "\n");

    const bool contentTestPassed =
        content.startsWith(QStringLiteral("Record Type,Field,Value\n"))
        && content.contains(QStringLiteral("Format,Format ID,\"com.frame-lab.benchmark-session\"\n"))
        && content.contains(QStringLiteral("Format,Data Source,\"presentmon\"\n"))
        && content.contains(QStringLiteral("Format,Trust,\"真实采集 · 待服务端验证\"\n"))
        && content.contains(QStringLiteral("Benchmark,Protocol ID,\"frame-lab-standard\"\n"))
        && content.contains(QStringLiteral("Benchmark,Score,6000\n"))
        && content.contains(QStringLiteral("Benchmark,Standard Sample Candidate,false\n"))
        && content.contains(QStringLiteral(
            "Session,Game Name,\"测试,\"\"游戏\"\"\n第二行\"\n"))
        && content.contains(QStringLiteral(
            "Session,Resolution,\"2560x1440\"\n"))
        && content.contains(QStringLiteral(
            "Session,Ray Tracing Enabled,true\n"))
        && content.contains(QStringLiteral(
            "Session,Test Time,\"2026-08-08 12:34:56\"\n"))
        && content.contains(QStringLiteral(
            "Result,Frame Count,2\n"))
        && content.contains(QStringLiteral(
            "Result,Average Frame Time Ms,15\n"))
        && content.contains(QStringLiteral(
            "Result,P99 Frame Time Ms,20\n"))
        && content.contains(QStringLiteral("Frame,1,10\n"))
        && content.contains(QStringLiteral("Frame,2,20\n"))
        && !content.contains(QStringLiteral("OLD CONTENT"));

    if (!contentTestPassed) {
        std::cerr
            << "BenchmarkCsvExporter content test failed.\n"
            << content.toStdString()
            << '\n';
        return 1;
    }

    std::cout
        << "BenchmarkCsvExporter content and overwrite tests passed.\n";

    /*
     * 目录不是可写入的 CSV 文件，
     * 导出器必须返回 false。
     */
    if (exporter.exportSession(
            createCsvTestSession(),
            temporaryDirectory.path())) {
        std::cerr
            << "BenchmarkCsvExporter failure-path test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkCsvExporter failure-path test passed.\n";

    return 0;
}
