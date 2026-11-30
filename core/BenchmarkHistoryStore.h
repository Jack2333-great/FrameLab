#pragma once
#include "BenchmarkSession.h"
#include <QStringList>

/* 本地历史库：每次有效测试保存一份 JSON，不负责界面和指标计算。
 * 内容指纹去重，使重复加载/导出同一份记录不会增加历史样本。
 */
class BenchmarkHistoryStore
{
public:
    explicit BenchmarkHistoryStore(const QString& directory = QString());
    bool save(const BenchmarkSession& session, QString* error = nullptr) const;
    // 只返回同游戏、时间早于当前测试的记录；坏文件跳过并提供诊断。
    std::vector<BenchmarkSession> previous(const BenchmarkSession& current,
                                           QStringList* warnings = nullptr) const;
    QString directory() const { return root; }
    static QString gameKey(const QString& name);
    static QString fingerprint(const BenchmarkSession& session);
private:
    QString root;
};
