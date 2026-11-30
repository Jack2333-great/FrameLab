#include "MySqlHistoryRepository.h"
#include "BenchmarkHistoryStore.h"
#include "GameIdentity.h"
#include "BenchmarkJsonExporter.h"
#include "BenchmarkJsonLoader.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QUuid>

namespace {
QString safeError(const QSqlError& error)
{
    // 不返回 SQL 语句/连接密码，只报告错误类别和 MySQL 数字代码。
    return "MySQL 操作失败（代码 " + error.nativeErrorCode() + "），请检查连接、权限与项目表。";
}
}
MySqlHistoryRepository::MySqlHistoryRepository(bool validationTable)
    : connectionName("frame-lab-" + QUuid::createUuid().toString(QUuid::WithoutBraces)),
      table(validationTable ? "frame_sessions_validation" : "frame_sessions")
{
}
MySqlHistoryRepository::~MySqlHistoryRepository() { close(); }
void MySqlHistoryRepository::close()
{
    if (database.isValid()) database.close();
    database = QSqlDatabase();
    if (QSqlDatabase::contains(connectionName)) QSqlDatabase::removeDatabase(connectionName);
}
bool MySqlHistoryRepository::open(const MySqlConnectionSettings& settings, QString* error)
{
    close();
    if (error) error->clear();
    if (settings.database != "frame_lab" || settings.user.isEmpty()) {
        if (error) *error = "只连接本项目的 frame_lab 数据库。"; return false;
    }
    database = QSqlDatabase::addDatabase("QMYSQL", connectionName);
    database.setHostName(settings.host); database.setPort(settings.port); database.setDatabaseName(settings.database);
    database.setConnectOptions("MYSQL_OPT_CONNECT_TIMEOUT=3;MYSQL_OPT_READ_TIMEOUT=3;MYSQL_OPT_WRITE_TIMEOUT=3");
    if (!database.open(settings.user,settings.password)) {
        if (error) *error = safeError(database.lastError()); close(); return false;
    }
    bool valid;
    {
        QSqlQuery check(database);
        valid = check.exec("SELECT id,game_key,test_time_ms,payload FROM " + table + " LIMIT 0");
        if (!valid && error) *error = safeError(check.lastError());
    }
    if (!valid) close();
    return valid;
}
bool MySqlHistoryRepository::initializeSchema(QSqlDatabase& admin, QString* error)
{
    for (const QString& name : {QString("frame_sessions"), QString("frame_sessions_validation")}) {
        QSqlQuery query(admin);
        const QString sql = "CREATE TABLE IF NOT EXISTS frame_lab." + name
            + " (id CHAR(64) CHARACTER SET ascii COLLATE ascii_bin PRIMARY KEY,"
              "game_key VARCHAR(256) CHARACTER SET utf8mb4 COLLATE utf8mb4_bin NOT NULL,"
              "test_time_ms BIGINT NOT NULL,payload JSON NOT NULL,"
              "INDEX game_time(game_key,test_time_ms)) ENGINE=InnoDB COMMENT='Frame Lab history v1'";
        if (!query.exec(sql)) { if (error) *error = safeError(query.lastError()); return false; }
    }
    return true;
}
bool MySqlHistoryRepository::save(const BenchmarkSession& s, QString* error)
{
    if (error) error->clear();
    auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto key = BenchmarkHistoryStore::gameKey(s.gameName);
    BenchmarkSession verified;
    const auto payload = BenchmarkJsonExporter().serialize(s);
    if (key.isEmpty() || key.size() > 256 || s.frames.empty() || !BenchmarkJsonLoader().parse(payload,verified))
        return fail("无效测试不能保存到 MySQL。");
    if (!isOpen()) return fail("MySQL 未连接，本地 SQLite 仍可使用。");
    if (!database.transaction()) return fail(safeError(database.lastError()));
    const auto id=BenchmarkHistoryStore::fingerprint(s);
    QSqlQuery existingQuery(database);
    existingQuery.prepare("SELECT payload FROM " + table + " WHERE id=? FOR UPDATE");
    existingQuery.addBindValue(id);
    if(!existingQuery.exec()){database.rollback();return fail(safeError(existingQuery.lastError()));}
    if(existingQuery.next()){
        BenchmarkSession existing;
        if(BenchmarkJsonLoader().parse(existingQuery.value(0).toString().toUtf8(),existing)
            && benchmarkTrustRank(existing)>=benchmarkTrustRank(s)) {
            if(!database.commit()){database.rollback();return fail(safeError(database.lastError()));}
            return true;
        }
    }
    QSqlQuery query(database);
    // 所有用户值绑定参数，不拼接游戏名或 JSON，主键保证重复导入只保留一份。
    query.prepare("INSERT INTO " + table + " (id,game_key,test_time_ms,payload) VALUES (?,?,?,?)"
        " ON DUPLICATE KEY UPDATE payload=VALUES(payload)");
    query.addBindValue(id); query.addBindValue(key);
    query.addBindValue(s.testTime.toMSecsSinceEpoch()); query.addBindValue(QString::fromUtf8(payload));
    if (!query.exec()) { database.rollback(); return fail(safeError(query.lastError())); }
    if (!database.commit()) { database.rollback(); return fail(safeError(database.lastError())); }
    return true;
}
std::vector<BenchmarkSession> MySqlHistoryRepository::all(QStringList* warnings) const
{
    if (warnings) warnings->clear();
    std::vector<BenchmarkSession> sessions;
    QSqlQuery query(database);
    query.setForwardOnly(true);
    if (!isOpen() || !query.exec("SELECT id,payload,test_time_ms,game_key FROM " + table + " ORDER BY test_time_ms DESC,id")) {
        if (warnings) warnings->append("MySQL 历史读取失败，仍显示本地记录。");
        return sessions;
    }
    while (query.next()) {
        BenchmarkSession s;
        if (BenchmarkJsonLoader().parse(query.value(1).toString().toUtf8(),s)
            && !s.frames.empty() && !BenchmarkHistoryStore::gameKey(s.gameName).isEmpty()
            && BenchmarkHistoryStore::gameKey(s.gameName)==BenchmarkHistoryStore::gameKey(query.value(3).toString())
            && s.testTime.toMSecsSinceEpoch()==query.value(2).toLongLong()
            && BenchmarkHistoryStore::fingerprint(s)==query.value(0).toString()) sessions.push_back(std::move(s));
        else if (warnings) warnings->append("跳过不一致的 MySQL 历史记录。");
    }
    if (query.lastError().isValid() && warnings) warnings->append("MySQL 历史读取中断，列表可能不完整。");
    return sessions;
}

std::vector<BenchmarkSession> MySqlHistoryRepository::previous(const BenchmarkSession& current, QStringList* warnings) const
{
    if (warnings) warnings->clear();
    std::vector<BenchmarkSession> history;
    const auto key = BenchmarkHistoryStore::gameKey(current.gameName);
    if (key.isEmpty() || !current.testTime.isValid()) return history;
    if (!isOpen()) { if (warnings) warnings->append("MySQL 未连接，使用本地历史。"); return history; }
    QSqlQuery query(database);
    QStringList keys{key};
    if (key == "counter-strike 2") keys.append(GameIdentity::counterStrike2Aliases());
    const QStringList placeholders(keys.size(), QStringLiteral("?"));
    query.prepare("SELECT id,payload,test_time_ms FROM " + table + " WHERE game_key IN ("
        + placeholders.join(',') + ") AND test_time_ms<? ORDER BY test_time_ms DESC,id");
    for (const auto& alias : keys) query.addBindValue(alias);
    query.addBindValue(current.testTime.toMSecsSinceEpoch());
    if (!query.exec()) { if (warnings) warnings->append(safeError(query.lastError())); return history; }
    while (query.next()) {
        BenchmarkSession s;
        if (BenchmarkJsonLoader().parse(query.value(1).toString().toUtf8(), s)
            && BenchmarkHistoryStore::gameKey(s.gameName) == key && s.testTime < current.testTime && !s.frames.empty()
            && s.testTime.toMSecsSinceEpoch() == query.value(2).toLongLong()
            && BenchmarkHistoryStore::fingerprint(s) == query.value(0).toString()) history.push_back(std::move(s));
        else if (warnings) warnings->append("跳过不一致的 MySQL 历史记录。");
    }
    if (query.lastError().isValid() && warnings) warnings->append(safeError(query.lastError()));
    return history;
}
