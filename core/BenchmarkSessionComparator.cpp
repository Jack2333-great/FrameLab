#include "BenchmarkSessionComparator.h"
#include "BenchmarkHistoryStore.h"
#include <algorithm>
#include <cmath>
#include <QHash>
#include "DetailedGameSettings.h"
#include "BenchmarkEnvironmentSnapshot.h"

std::optional<double> BenchmarkMetricComparison::percent(double current, double baseline)
{
    if (!std::isfinite(current) || !std::isfinite(baseline) || baseline <= 0) return std::nullopt;
    const double result = (current / baseline - 1.0) * 100.0;
    return std::isfinite(result) ? std::optional<double>(result) : std::nullopt;
}

namespace {
QString independentConfiguration(const BenchmarkSession& s)
{
    auto values=s.savedGameSettings;values.remove("来源文件");values.remove("读取时间");
    values.remove("识别规则");values.remove("规则库版本");
    const auto raw=DetailedGameSettings::raw(values);
    if(!raw.isEmpty())values=raw;
    else for(auto it=values.begin();it!=values.end();) {
        if(DetailedGameSettings::metadata(it.key()))it=values.erase(it);else ++it;
    }
    QStringList parts;
    for(auto it=values.cbegin();it!=values.cend();++it)parts << it.key()+"="+it.value();
    return parts.isEmpty()?QStringLiteral("Unknown"):parts.join(" · ");
}
QStringList configuration(const BenchmarkSession& s)
{
    auto text = [](const QString& value) { return value.trimmed().isEmpty() ? QString("Unknown") : value.trimmed(); };
    return {text(s.resolution), text(s.graphicsPreset),
        !s.rayTracingKnown ? "未知" : s.rayTracingEnabled ? "开启" : "关闭",
        text(s.rayTracingPreset), text(s.upscalingMethod), text(s.upscalingQualityMode), text(s.cpuName), text(s.gpuName),
        independentConfiguration(s)};
}
}

BenchmarkComparison BenchmarkSessionComparator::compare(const BenchmarkSession& current,
                                                       const std::vector<BenchmarkSession>& history)
{
    BenchmarkSummaryList rows;
    for(const auto& s:history)if(!s.frames.empty())rows.push_back({BenchmarkHistoryStore::fingerprint(s),s});
    return compareSummaries(current,rows);
}

BenchmarkComparison BenchmarkSessionComparator::compareSummaries(const BenchmarkSession& current,
                                                               const BenchmarkSummaryList& history)
{
    BenchmarkComparison result;
    std::vector<const BenchmarkSession*> valid;
    QStringList seen;
    QHash<const BenchmarkSession*,QString> ids;
    const auto key = BenchmarkHistoryStore::gameKey(current.gameName);
    if (key.isEmpty() || !current.testTime.isValid() || current.frames.empty()) return result;
    for (const auto& row : history) {
        const auto& s=row.session; const auto& id=row.id;
        if (BenchmarkHistoryStore::gameKey(s.gameName) == key && s.testTime.isValid()
            && s.testTime < current.testTime && s.result.frameCount>0 && !id.isEmpty() && !seen.contains(id)) {
            seen.append(id);
            ids.insert(&s,id);
            valid.push_back(&s);
        }
    }
    if (valid.empty()) return result;
    std::sort(valid.begin(), valid.end(), [&ids](auto a, auto b) {
        return a->testTime == b->testTime ? ids.value(a) < ids.value(b)
                                       : a->testTime > b->testTime;
    });
    result.count = static_cast<int>(valid.size());
    result.previousTime = valid.front()->testTime;
    // 每份 Session 权重相同，不按帧数加权，也不平均拼接后的帧时间。
    auto metric = [&](const QString& name, double BenchmarkResult::*member, bool higher) {
        double mean = 0;
        for (size_t i = 0; i < valid.size(); ++i)
            mean += (valid[i]->result.*member - mean) / double(i + 1);
        result.metrics.push_back({name, higher, current.result.*member, mean, valid.front()->result.*member});
    };
    metric("平均 FPS", &BenchmarkResult::averageFps, true);
    metric("1% Low FPS", &BenchmarkResult::onePercentLowFps, true);
    metric("0.1% Low FPS", &BenchmarkResult::zeroPointOnePercentLowFps, true);
    metric("平均帧时间 (ms)", &BenchmarkResult::averageFrameTimeMs, false);
    metric("P95 帧时间 (ms)", &BenchmarkResult::p95FrameTimeMs, false);
    metric("P99 帧时间 (ms)", &BenchmarkResult::p99FrameTimeMs, false);
    QStringList names = {"分辨率", "画质", "光线追踪", "光追档位", "超分技术", "超分质量", "CPU", "GPU"};
    if(independentConfiguration(current)!="Unknown"
        ||std::any_of(valid.begin(),valid.end(),[](const auto* s){return independentConfiguration(*s)!="Unknown";}))
        names << "独立图形设置";
    const auto now = configuration(current), last = configuration(*valid.front());
    for (int i = 0; i < names.size(); ++i) {
        BenchmarkConfigComparison row;
        row.name = names[i]; row.current = now[i]; row.previous = last[i];
        for (auto s : valid) {
            const auto value = configuration(*s)[i];
            if (!row.historical.contains(value)) row.historical.append(value);
        }
        row.historical.sort();
        row.changedFromHistory = row.historical.size() != 1 || row.historical.front() != row.current;
        row.changedFromPrevious = row.previous != row.current;
        result.mixedConfiguration |= row.historical.size() > 1;
        result.configurations.push_back(std::move(row));
    }
    const auto labels=BenchmarkEnvironmentSnapshot::labels();
    for(const auto& key:QStringList{"osBuild","gpuDriver","memoryInstalled","memoryRate","refreshRate","desktopResolution","powerSource","powerPlan","frameGeneration"}) {
        if(!current.environmentSnapshot.contains(key) && std::none_of(valid.begin(),valid.end(),[&](const auto* old){return old->environmentSnapshot.contains(key);}))continue;
        auto value=[&key](const BenchmarkSession& s){const auto v=s.environmentSnapshot.value(key);return v.isEmpty()?QString("未获取"):v;};
        BenchmarkConfigComparison row;row.name=labels.value(key);row.current=value(current);row.previous=value(*valid.front());
        for(auto* s:valid)if(!row.historical.contains(value(*s)))row.historical<<value(*s);
        row.historical.sort();row.changedFromPrevious=row.current!=row.previous;
        row.changedFromHistory=row.historical.size()!=1 || row.historical.front()!=row.current;
        result.mixedConfiguration|=row.historical.size()>1;result.configurations.push_back(std::move(row));
    }
    return result;
}
