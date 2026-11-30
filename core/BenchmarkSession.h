#pragma once

#include <QString>
#include <QDateTime>
#include <QMap>
#include <vector>

#include "FrameData.h"
#include "DisplayedFrame.h"
#include "BenchmarkResult.h"
#include "BenchmarkProvenance.h"
#include "BenchmarkHardwareData.h"

struct BenchmarkSession
{
    // 文件/算法来源信息是未来排行榜的信任边界，不参与用户可编辑环境。
    BenchmarkDataSource dataSource=BenchmarkDataSource::LegacyUnverified;
    int formatVersion=0;
    QString clientVersion;
    QString analyzerVersion;
    bool importedRecord=false;
    // 单调时钟采集诊断；-1表示旧记录未测量。不是可防伪的服务器证据。
    double captureWallDurationMs = -1.0;
    double maximumFrameGapMs = 0.0;
    std::vector<BenchmarkHardwareSeries> hardwareSeries;
    bool hardwareSamplesTruncated = false;
    std::vector<DisplayedFrame> displayFrames;
    bool displaySamplesTruncated = false;
    // 标准测试与评分版本独立于分析器版本，未来升级时旧成绩仍能解释。
    QString protocolId;
    int protocolVersion=0;
    int scoreVersion=0;
    QString gameName;
    QString resolution;

    QString graphicsPreset;

    bool rayTracingEnabled = false;
    // false 表示未确认光追设置；与明确关闭（Known=true, Enabled=false）区分。
    bool rayTracingKnown = true;
    QString rayTracingPreset;

    QString upscalingMethod;
    QString upscalingQualityMode;
    // 只读配置附件在录制开始时一起冻结；来源仅保存文件名，不导出用户目录/账户。
    QMap<QString, QString> savedGameSettings;
    // 测试开始时冻结的系统/内存/驱动/显示/电源信息；旧记录为空，不重新探测回填。
    QMap<QString, QString> environmentSnapshot;

    QString cpuName;
    QString gpuName;

    QDateTime testTime;

    std::vector<FrameData> frames;
    BenchmarkResult result;
};

// 这里只表示可提交给未来服务端继续验证；并不等于成绩已经可信或已上榜。
inline bool canEnterLeaderboardValidation(const BenchmarkSession& session)
{
    return session.dataSource==BenchmarkDataSource::PresentMon
        && !session.importedRecord
        && session.formatVersion==BenchmarkFormat::CurrentSchemaVersion
        && BenchmarkFormat::supportsClient(session.clientVersion)
        && session.analyzerVersion==BenchmarkFormat::AnalyzerVersion;
}

inline int benchmarkTrustRank(const BenchmarkSession& session)
{
    const bool currentMetadata=session.formatVersion==BenchmarkFormat::CurrentSchemaVersion
        && BenchmarkFormat::supportsClient(session.clientVersion)
        && session.analyzerVersion==BenchmarkFormat::AnalyzerVersion;
    return benchmarkTrustRank(session.dataSource,session.importedRecord,currentMetadata);
}
