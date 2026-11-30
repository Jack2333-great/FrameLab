#pragma once
#include <QString>
#include "AppVersion.h"

/* 测试来源由程序内部设置，不能由用户在环境编辑器里填写。
 * 来源和版本只决定能否进入未来的服务端验证流程，不代表已经通过验证。
 */
enum class BenchmarkDataSource
{
    LegacyUnverified,
    PresentMon,
    DevelopmentSimulation
};

namespace BenchmarkFormat
{
inline constexpr int CurrentSchemaVersion=3;
inline const QString FormatId="com.frame-lab.benchmark-session";
inline const QString Producer="Frame Lab";
inline const QString ClientVersion=QString::fromLatin1(FrameLabVersion::Application);
inline const QString AnalyzerVersion=QString::fromLatin1(FrameLabVersion::Analyzer);
inline bool supportsClient(const QString& version) { return version==ClientVersion || version==QStringLiteral("0.5.0-dev"); }
}

inline QString benchmarkDataSourceKey(BenchmarkDataSource source)
{
    switch(source) {
    case BenchmarkDataSource::PresentMon: return "presentmon";
    case BenchmarkDataSource::DevelopmentSimulation: return "development-simulation";
    default: return "legacy-unverified";
    }
}

inline bool parseBenchmarkDataSource(const QString& key,BenchmarkDataSource& source)
{
    if(key=="presentmon")source=BenchmarkDataSource::PresentMon;
    else if(key=="development-simulation")source=BenchmarkDataSource::DevelopmentSimulation;
    else if(key=="legacy-unverified")source=BenchmarkDataSource::LegacyUnverified;
    else return false;
    return true;
}

inline QString benchmarkTrustLabel(BenchmarkDataSource source,bool imported)
{
    if(imported)return "Frame Lab 导入 · 不可直接打榜";
    if(source==BenchmarkDataSource::PresentMon)return "真实采集 · 待服务端验证";
    if(source==BenchmarkDataSource::DevelopmentSimulation)return "开发模拟 · 不可打榜";
    return "旧版未验证 · 不可打榜";
}

// 同一测试内容重复出现时只保留可信度更高的副本，防止导入文件覆盖本机原始采集。
inline int benchmarkTrustRank(BenchmarkDataSource source,bool imported,bool currentMetadata)
{
    if(imported)return 0;
    if(source==BenchmarkDataSource::PresentMon)return currentMetadata?30:20;
    if(source==BenchmarkDataSource::DevelopmentSimulation)return 10;
    return 5;
}
