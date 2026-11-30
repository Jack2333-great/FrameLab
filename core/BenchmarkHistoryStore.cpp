#include "BenchmarkHistoryStore.h"
#include "BenchmarkEnvironmentSnapshot.h"
#include "GameIdentity.h"
#include <QJsonDocument>
#include "BenchmarkJsonExporter.h"
#include "BenchmarkJsonLoader.h"
#include <QStandardPaths>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QSaveFile>
#include <algorithm>

BenchmarkHistoryStore::BenchmarkHistoryStore(const QString& directory)
    : root(directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                               + "/history" : directory)
{
}

QString BenchmarkHistoryStore::gameKey(const QString& name)
{
    return GameIdentity::key(name);
}

QString BenchmarkHistoryStore::fingerprint(const BenchmarkSession& s)
{
    // 固定序列化版本和字段顺序，指纹不受 JSON 空白/字段排列影响。
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    // 仅重建游戏索引，旧报告 ID、备注、事件和回收站引用继续使用原指纹。
    const QString legacyName = s.gameName.trimmed().toCaseFolded();
    stream << (legacyName == "unknown" ? QString{} : legacyName) << s.resolution << s.graphicsPreset
           << s.rayTracingKnown << s.rayTracingEnabled << s.rayTracingPreset
           << s.upscalingMethod << s.upscalingQualityMode << s.cpuName << s.gpuName
           << s.testTime.toMSecsSinceEpoch() << quint64(s.frames.size());
    for (const auto& f : s.frames) stream << f.frameIndex << f.frameTimeMs;
    const auto& r = s.result;
    stream << r.frameCount << r.averageFps << r.averageFrameTimeMs << r.minFps << r.maxFps
           << r.onePercentLowFps << r.zeroPointOnePercentLowFps << r.p95FrameTimeMs << r.p99FrameTimeMs;
    // 空附件保持既有记录指纹；新快照的独立画质选项也参与内容去重。
    if(!s.savedGameSettings.isEmpty()) stream << QStringLiteral("savedGameSettings-v1") << s.savedGameSettings;
    // JSON 会把空 QString 与 null QString 都存成空文本，指纹使用同一规范避免读回后身份变化。
    if(!s.environmentSnapshot.isEmpty())stream<<QStringLiteral("environmentSnapshot-v1")
        <<QJsonDocument(BenchmarkEnvironmentSnapshot::json(s.environmentSnapshot)).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool BenchmarkHistoryStore::save(const BenchmarkSession& session, QString* error) const
{
    if (error) error->clear();
    auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (gameKey(session.gameName).isEmpty() || !session.testTime.isValid() || session.frames.empty())
        return fail("历史记录需要明确的游戏名、有效时间和至少一帧数据。");
    if (!QDir().mkpath(root)) return fail("无法创建历史目录：" + root);
    // 先用现有导出器生成 JSON，再经严格 Loader 校验，最后原子提交。
    // 中途写入失败不会破坏已经存在的历史文件。
    // 不叠加 QTemporaryFile 与 QSaveFile：Windows 临时句柄会阻止原子替换。
    const QByteArray bytes=BenchmarkJsonExporter().serialize(session);
    BenchmarkSession verified;
    if (!BenchmarkJsonLoader().parse(bytes, verified)) return fail("历史 JSON 校验失败。");
    const auto destination = QDir(root).filePath(fingerprint(session) + ".json");
    BenchmarkSession existing;
    if (BenchmarkJsonLoader().loadSession(destination, existing)
        && fingerprint(existing) == fingerprint(session)
        && benchmarkTrustRank(existing)>=benchmarkTrustRank(session)) return true;
    QSaveFile output(destination);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit())
        return fail("历史保存失败：" + output.errorString());
    return true;
}

std::vector<BenchmarkSession> BenchmarkHistoryStore::previous(const BenchmarkSession& current, QStringList* warnings) const
{
    if (warnings) warnings->clear();
    std::vector<BenchmarkSession> sessions;
    const auto key = gameKey(current.gameName);
    if (key.isEmpty() || !current.testTime.isValid()) return sessions;
    QDir directory(root);
    if (!directory.exists()) return sessions;
    if (!directory.isReadable()) {
        if (warnings) warnings->append("历史目录不可读：" + root);
        return sessions;
    }
    QStringList seen;
    const auto currentId = fingerprint(current);
    for (const auto& name : directory.entryList({"*.json"}, QDir::Files, QDir::Name)) {
        BenchmarkSession s;
        if (!BenchmarkJsonLoader().loadSession(directory.filePath(name), s)) {
            if (warnings) warnings->append("跳过无效历史文件：" + name);
            continue;
        }
        const auto id = fingerprint(s);
        if (gameKey(s.gameName) == key && s.testTime < current.testTime
            && !s.frames.empty() && id != currentId && !seen.contains(id)) {
            seen.append(id);
            sessions.push_back(std::move(s));
        }
    }
    // 最近的一份放在前面；相同时间以指纹确定稳定顺序，不猜测先后。
    std::sort(sessions.begin(), sessions.end(), [](const auto& a, const auto& b) {
        return a.testTime == b.testTime ? fingerprint(a) < fingerprint(b) : a.testTime > b.testTime;
    });
    return sessions;
}
