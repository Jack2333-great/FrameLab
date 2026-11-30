#include "core/BenchmarkHistoryStore.h"
#include "core/BenchmarkSessionComparator.h"
#include "core/BenchmarkJsonLoader.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <iostream>
#include <cmath>

// 构造字段完整的 Session，测试不依赖用户已有历史或真实游戏。
BenchmarkSession makeSession(const QString& game, int day, double fps, int frames = 2)
{
    BenchmarkSession s;
    s.gameName = game; s.resolution = "1920x1080"; s.graphicsPreset = "High";
    s.rayTracingPreset = "Off"; s.upscalingMethod = "Off"; s.upscalingQualityMode = "Off";
    s.cpuName = "CPU A"; s.gpuName = "GPU A";
    s.testTime = QDateTime::fromString(QString("2026-09-%1T12:00:00.000Z").arg(day, 2, 10, QChar('0')), Qt::ISODateWithMs);
    for (int i = 0; i < frames; ++i) s.frames.push_back({double(i), 1000.0 / fps});
    s.result.frameCount = frames;
    s.result.averageFps = s.result.minFps = s.result.maxFps = fps;
    s.result.onePercentLowFps = s.result.zeroPointOnePercentLowFps = fps;
    s.result.averageFrameTimeMs = s.result.p95FrameTimeMs = s.result.p99FrameTimeMs = 1000.0 / fps;
    return s;
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    BenchmarkHistoryStore store(temporary.filePath("history"));
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        if (!ok) ++failures;
    };
    auto old = makeSession("  Test GAME  ", 10, 50, 30);
    auto last = makeSession("test game", 11, 100);
    auto current = makeSession("Test Game", 12, 120);
    auto future = makeSession("Test Game", 13, 200);
    auto other = makeSession("Other Game", 11, 500);
    check(store.previous(current).empty(), "no directory yields no comparison");
    check(store.save(old) && store.save(last) && store.save(current) && store.save(future) && store.save(other), "save valid sessions");
    check(store.save(last) && QDir(store.directory()).entryList({"*.json"}, QDir::Files).size() == 5, "saving duplicate is idempotent");
    auto trusted=makeSession("Trust Game",14,90);
    trusted.dataSource=BenchmarkDataSource::PresentMon;
    trusted.formatVersion=BenchmarkFormat::CurrentSchemaVersion;
    trusted.clientVersion=BenchmarkFormat::ClientVersion;
    trusted.analyzerVersion=BenchmarkFormat::AnalyzerVersion;
    auto imported=trusted; imported.importedRecord=true;
    check(store.save(imported)&&store.save(trusted)&&store.save(imported),"higher-trust local record wins duplicate imports");
    BenchmarkSession storedTrust;
    const auto trustPath=QDir(store.directory()).filePath(BenchmarkHistoryStore::fingerprint(trusted)+".json");
    check(BenchmarkJsonLoader().loadSession(trustPath,storedTrust)&&!storedTrust.importedRecord
          && canEnterLeaderboardValidation(storedTrust),"JSON history preserves local capture provenance");
    BenchmarkHistoryStore reopened(store.directory());
    auto history = reopened.previous(current);
    check(history.size() == 2 && history.front().testTime == last.testTime, "persistent same-game past-only newest first");
    auto comparison = BenchmarkSessionComparator::compare(current, {old, last, last, current, future, other});
    check(comparison.count == 2 && std::abs(comparison.metrics[0].average - 75) < 0.001
          && comparison.metrics[0].previous == 100, "equal test weights and deduplication");
    check(comparison.previousTime == last.testTime && !comparison.mixedConfiguration, "previous chosen by timestamp");
    auto metadataCurrent=current,metadataPrevious=last;
    metadataCurrent.savedGameSettings={{"MSAA","4×"},{"识别规则","cs2"},{"规则库版本","3"}};
    metadataPrevious.savedGameSettings={{"MSAA","4×"},{"识别规则","cs2-old"},{"规则库版本","1"}};
    const auto metadataComparison=BenchmarkSessionComparator::compare(metadataCurrent,{metadataPrevious});
    check(!metadataComparison.configurations.back().changedFromPrevious,
          "rule metadata changes alone do not change the game configuration comparison");
    check(BenchmarkSessionComparator::compare(current, {other}).count == 0, "different game never compared");
    check(BenchmarkSessionComparator::compare(old, history).count == 0, "loading oldest record has no previous baseline");
    auto unknown = current; unknown.gameName = " Unknown ";
    check(!store.save(unknown) && store.previous(unknown).empty()
          && BenchmarkSessionComparator::compare(unknown, {old}).count == 0, "unknown game excluded");
    unknown.gameName.clear(); check(!store.save(unknown), "empty game excluded");
    check(std::abs(*BenchmarkMetricComparison::percent(120, 100) - 20) < 0.0001
          && !BenchmarkMetricComparison::percent(120, 0), "percentage and zero baseline");
    old.graphicsPreset = "Low";
    current.resolution = "2560x1440";
    comparison = BenchmarkSessionComparator::compare(current, {old, last});
    check(comparison.mixedConfiguration && comparison.configurations[1].historical.size() == 2,
          "mixed historical configuration surfaced");
    check(comparison.configurations[0].changedFromPrevious && comparison.configurations[0].changedFromHistory,
          "changed resolution highlighted against both baselines");
    check(!comparison.configurations[6].changedFromPrevious, "unchanged CPU not highlighted");
    current.rayTracingKnown = false;
    comparison = BenchmarkSessionComparator::compare(current, {last});
    check(comparison.configurations[2].changedFromPrevious && comparison.configurations[2].current == "未知",
          "unknown ray tracing differs from off");
    QFile broken(QDir(store.directory()).filePath("broken.json"));
    check(broken.open(QIODevice::WriteOnly) && broken.write("broken") == 6, "malformed fixture"); broken.close();
    QStringList warnings;
    check(store.previous(current, &warnings).size() == 2 && warnings.size() == 1, "bad file skipped with diagnostic");
    // 复制同一内容到别的文件名，读取时仍只计一次。
    const auto original = QDir(store.directory()).filePath(BenchmarkHistoryStore::fingerprint(last) + ".json");
    check(QFile::copy(original, QDir(store.directory()).filePath("duplicate.json"))
          && store.previous(current).size() == 2, "duplicate import excluded from mean");
    QFile blocker(temporary.filePath("blocker"));
    check(blocker.open(QIODevice::WriteOnly), "write failure fixture"); blocker.close();
    QString error;
    check(!BenchmarkHistoryStore(blocker.fileName()).save(current, &error) && !error.isEmpty(), "save failure reported");
    auto invalid = current; invalid.result.frameCount = 999;
    check(!store.save(invalid, &error), "invalid result rejected before commit");
    auto empty = current; empty.frames.clear();
    check(!store.save(empty), "zero-frame result not archived");
    check(QDir(store.directory()).entryList({"pending-*"}, QDir::Files).isEmpty(), "temporary writes cleaned");
    return failures ? 1 : 0;
}
