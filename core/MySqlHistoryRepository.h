#pragma once
#include "MySqlConnectionSettings.h"
#include "BenchmarkSession.h"
#include <QSqlDatabase>
#include <QStringList>

/* MySQL 历史仓库：索引字段用于检索，完整 Session 使用 JSON 保留。
 * 连接和查询必须在创建本对象的线程使用，不复制仓库或共享 Qt SQL 连接。
 */
class MySqlHistoryRepository
{
public:
    explicit MySqlHistoryRepository(bool validationTable = false);
    ~MySqlHistoryRepository();
    MySqlHistoryRepository(const MySqlHistoryRepository&) = delete;
    MySqlHistoryRepository& operator=(const MySqlHistoryRepository&) = delete;
    // 使用专用账号建立独立连接；error 只含安全摘要，不含 SQL 或密码。
    bool open(const MySqlConnectionSettings& settings, QString* error = nullptr);
    // 先释放连接句柄，再移除 Qt 连接注册，避免悬空的 SQL 引用。
    void close();
    bool isOpen() const { return database.isOpen(); }
    // 严格验证整个 Session，用事务写入；内容指纹让重复同步保持幂等。
    bool save(const BenchmarkSession& session, QString* error = nullptr);
    // 浏览列表使用全游戏快照，调用者放在后台执行；严格检查索引与正文一致。
    std::vector<BenchmarkSession> all(QStringList* warnings = nullptr) const;
    // 按当前游戏和时间检索更早测试；坏记录跳过并写入 warnings。
    std::vector<BenchmarkSession> previous(const BenchmarkSession& current, QStringList* warnings = nullptr) const;
    // 仅供管理员建立两张已知名称的表；运行账号不拥有建库/建表权限。
    static bool initializeSchema(QSqlDatabase& admin, QString* error = nullptr);
private:
    QString connectionName;
    QString table;
    QSqlDatabase database;
};
