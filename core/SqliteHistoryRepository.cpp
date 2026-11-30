#include "SqliteHistoryRepository.h"
#include "BenchmarkHistoryStore.h"
#include "BenchmarkRunContext.h"
#include "GameIdentity.h"
#include <cmath>
#include "BenchmarkJsonExporter.h"
#include "BenchmarkJsonLoader.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QFileInfo>
#include <QDir>
#include <QUuid>
#include <algorithm>
#include <limits>

namespace {
const QString eligibleSummary = QStringLiteral(" AND json_extract(metadata,'$.benchmark.leaderboardCandidate')=1"
    " AND lower(trim(json_extract(metadata,'$.session.resolution'))) NOT IN ('','unknown')");

QString sqliteError(const QSqlError& error)
{
    // 不把完整 SQL 写到界面或日志，避免以后字段中出现个人信息时被意外泄露。
    return "SQLite 操作失败："+error.driverText();
}
}

SqliteHistoryRepository::SqliteHistoryRepository()
    : connectionName("frame-lab-local-"+QUuid::createUuid().toString(QUuid::WithoutBraces))
{
}
SqliteHistoryRepository::~SqliteHistoryRepository() { close(); }

void SqliteHistoryRepository::close()
{
    cursorPage={};cursorDataVersion=-1;cursorChanges=-1;
    pagePositions.clear();
    if (database.isValid()) database.close();
    database=QSqlDatabase();
    if (QSqlDatabase::contains(connectionName)) QSqlDatabase::removeDatabase(connectionName);
}

bool SqliteHistoryRepository::open(const QString& filePath,QString* error,bool deferBackfill)
{
    close();
    if (error) error->clear();
    if (filePath.trimmed().isEmpty()) { if(error)*error="SQLite 文件路径为空。"; return false; }
    const QFileInfo info(filePath);
    if (!QDir().mkpath(info.absolutePath())) { if(error)*error="无法创建 SQLite 数据目录。"; return false; }
    database=QSqlDatabase::addDatabase("QSQLITE",connectionName);
    database.setDatabaseName(info.absoluteFilePath());
    database.setConnectOptions("QSQLITE_BUSY_TIMEOUT=3000");
    if (!database.open()) { if(error)*error=sqliteError(database.lastError()); close(); return false; }
    path=info.absoluteFilePath();
    QSqlQuery pragma(database);
    if (!pragma.exec("PRAGMA foreign_keys=ON")) {
        if(error)*error=sqliteError(pragma.lastError()); close(); return false;
    }
    if (!initializeSchema(error)) { close(); return false; }
    if (!deferBackfill) {
        QString cursor;
        int count=0;
        do { count=backfillSummaries(cursor,16,error); } while(count==16);
        if(count<0){close();return false;}
    }
    return true;
}

bool SqliteHistoryRepository::initializeSchema(QString* error)
{
    QSqlQuery version(database);
    if (!version.exec("PRAGMA user_version") || !version.next()) {
        if(error)*error=sqliteError(version.lastError()); return false;
    }
    const int schemaVersion=version.value(0).toInt();
    if (schemaVersion>1) { if(error)*error="SQLite 历史库版本高于当前程序支持范围。"; return false; }
    if (!database.transaction()) { if(error)*error=sqliteError(database.lastError()); return false; }
    QSqlQuery query(database);
    bool ok=query.exec("CREATE TABLE IF NOT EXISTS benchmark_sessions("
        "id TEXT PRIMARY KEY NOT NULL,game_key TEXT NOT NULL,test_time_ms INTEGER NOT NULL,"
        "payload BLOB NOT NULL,created_at_ms INTEGER NOT NULL)")
        && query.exec("CREATE INDEX IF NOT EXISTS benchmark_game_time ON benchmark_sessions(game_key,test_time_ms DESC)")
        && query.exec("CREATE TABLE IF NOT EXISTS benchmark_trash(id TEXT PRIMARY KEY NOT NULL,deleted_at_ms INTEGER NOT NULL)")
        && query.exec("CREATE TABLE IF NOT EXISTS benchmark_summaries(id TEXT PRIMARY KEY REFERENCES benchmark_sessions(id) ON DELETE CASCADE,game_key TEXT NOT NULL,game_name TEXT NOT NULL,configuration TEXT NOT NULL,test_time_ms INTEGER NOT NULL,metadata BLOB NOT NULL)")
        && query.exec("CREATE INDEX IF NOT EXISTS benchmark_summary_time ON benchmark_summaries(test_time_ms DESC,id)")
        && query.exec("CREATE INDEX IF NOT EXISTS benchmark_summary_game ON benchmark_summaries(game_key,test_time_ms DESC,id)")
        && query.exec("CREATE TRIGGER IF NOT EXISTS benchmark_summary_invalidate AFTER UPDATE OF payload ON benchmark_sessions BEGIN DELETE FROM benchmark_summaries WHERE id=NEW.id; END")
        && query.exec("CREATE TABLE IF NOT EXISTS benchmark_context(session_id TEXT PRIMARY KEY REFERENCES benchmark_sessions(id) ON DELETE CASCADE,group_name TEXT NOT NULL DEFAULT '',notes TEXT NOT NULL DEFAULT '',events BLOB NOT NULL)")
        && query.exec("CREATE INDEX IF NOT EXISTS benchmark_context_group ON benchmark_context(group_name)");
    // 两张索引表在同一事务里归并。原始报告、其指纹和显示名均原样保留。
    for (const auto& table : {QStringLiteral("benchmark_sessions"), QStringLiteral("benchmark_summaries")}) {
        if (!ok) break;
        ok=query.prepare("UPDATE "+table+" SET game_key=? WHERE game_key=?");
        for (const auto& alias : GameIdentity::counterStrike2Aliases()) {
            if (!ok) break;
            query.bindValue(0, GameIdentity::key(alias));
            query.bindValue(1, alias);
            ok=query.exec();
        }
    }
    ok=ok && query.exec("PRAGMA user_version=1") && database.commit();
    if (!ok) { const auto message=query.lastError().isValid()?sqliteError(query.lastError()):sqliteError(database.lastError());
        database.rollback(); if(error)*error=message; return false; }
    return true;
}

int SqliteHistoryRepository::backfillSummaries(QString& afterId,int maximum,QString* error)
{
    if(error)error->clear();
    maximum=qBound(1,maximum,32);
    // 有序游标确保损坏行不会永远反复阻塞后续回填。
    QSqlQuery missing(database); missing.setForwardOnly(true);
    missing.prepare("SELECT id,payload FROM benchmark_sessions WHERE id>? AND id NOT IN (SELECT id FROM benchmark_summaries) ORDER BY id LIMIT ?");
    missing.addBindValue(afterId.isNull()?QStringLiteral(""):afterId);missing.addBindValue(maximum);
    if(!missing.exec()) { if(error)*error=sqliteError(missing.lastError());return -1; }
    QVector<QPair<QString,QByteArray>> batch;
    while(missing.next()) {
        batch.append({missing.value(0).toString(),missing.value(1).toByteArray()});
    }
    missing.finish();
    if(!database.transaction()){if(error)*error=sqliteError(database.lastError());return -1;}
    for(const auto& item:batch){
        BenchmarkSession s;
        if(BenchmarkJsonLoader().parse(item.second,s) && BenchmarkHistoryStore::fingerprint(s)==item.first)
            if(!saveSummary(item.first,s,item.second,error)){database.rollback();return -1;}
    }
    if(!database.commit()){if(error)*error=sqliteError(database.lastError());database.rollback();return -1;}
    if(!batch.isEmpty())afterId=batch.back().first;
    return batch.size();
}

bool SqliteHistoryRepository::saveSummary(const QString& id,const BenchmarkSession& s,const QByteArray& payload,QString* error,const QByteArray& metadata)
{
    QSqlQuery q(database);
    q.prepare("INSERT OR REPLACE INTO benchmark_summaries(id,game_key,game_name,configuration,test_time_ms,metadata) VALUES(?,?,?,?,?,?)");
    q.addBindValue(id);q.addBindValue(BenchmarkHistoryStore::gameKey(s.gameName));q.addBindValue(s.gameName);
    q.addBindValue(BenchmarkSummary::configuration(s).toCaseFolded());q.addBindValue(s.testTime.toMSecsSinceEpoch());q.addBindValue(metadata.isEmpty()?BenchmarkSummary::metadata(payload):metadata);
    if(q.exec())return true;if(error)*error=sqliteError(q.lastError());return false;
}

bool SqliteHistoryRepository::save(const BenchmarkSession& s,QString* error)
{
    if(error)error->clear();
    auto fail=[&](const QString& text){if(error)*error=text;return false;};
    BenchmarkSession verified;
    const auto key=BenchmarkHistoryStore::gameKey(s.gameName);
    const auto payload=BenchmarkJsonExporter().serialize(s);
    if(key.isEmpty() || !s.testTime.isValid() || s.frames.empty() || !BenchmarkJsonLoader().parse(payload,verified))
        return fail("无效测试不能写入 SQLite 历史库。");
    return savePrepared(s,payload,BenchmarkHistoryStore::fingerprint(s),BenchmarkSummary::metadata(payload),error);
}

bool SqliteHistoryRepository::savePrepared(const BenchmarkSession& s,const QByteArray& payload,const QString& id,const QByteArray& metadata,QString* error,const QVariantMap& context)
{
    if(error)error->clear();auto fail=[&](const QString& text){if(error)*error=text;return false;};
    const auto key=BenchmarkHistoryStore::gameKey(s.gameName);
    if(!isOpen()) return fail("SQLite 历史库尚未打开。");
    if(!database.transaction())return fail(sqliteError(database.lastError()));
    QSqlQuery existingQuery(database);
    existingQuery.prepare("SELECT payload FROM benchmark_sessions WHERE id=?");
    existingQuery.addBindValue(id);
    if(!existingQuery.exec()){database.rollback();return fail(sqliteError(existingQuery.lastError()));}
    if(existingQuery.next()){
        BenchmarkSession existing;
        if(BenchmarkJsonLoader().parse(existingQuery.value(0).toByteArray(),existing)
            && benchmarkTrustRank(existing)>=benchmarkTrustRank(s)) {
            return database.commit()?true:fail(sqliteError(database.lastError()));
        }
    }
    QSqlQuery query(database);
    query.prepare("INSERT INTO benchmark_sessions(id,game_key,test_time_ms,payload,created_at_ms) VALUES(?,?,?,?,?) "
                  "ON CONFLICT(id) DO UPDATE SET payload=excluded.payload");
    query.addBindValue(id); query.addBindValue(key);
    query.addBindValue(s.testTime.toMSecsSinceEpoch()); query.addBindValue(payload);
    query.addBindValue(QDateTime::currentMSecsSinceEpoch());
    if(!query.exec()){database.rollback();return fail(sqliteError(query.lastError()));}
    if(!saveSummary(id,s,payload,error,metadata)){database.rollback();return false;}
    if(!context.isEmpty()) {
        const auto attachment=BenchmarkRunContext::normalized(context);
        QSqlQuery c(database);c.prepare("INSERT INTO benchmark_context(session_id,group_name,notes,events) VALUES(?,?,?,?) ON CONFLICT(session_id) DO NOTHING");
        c.addBindValue(id);c.addBindValue(attachment.value("group").toString());c.addBindValue(attachment.value("notes").toString());
        c.addBindValue(QJsonDocument::fromVariant(attachment.value("events")).toJson(QJsonDocument::Compact));
        if(!c.exec()){database.rollback();return fail(sqliteError(c.lastError()));}
    }
    if(!database.commit()){database.rollback();return fail(sqliteError(database.lastError()));}
    return true;
}

BenchmarkHistoryPage SqliteHistoryRepository::page(const BenchmarkHistoryQuery& filter)
{
    BenchmarkHistoryPage out;
    if(!isOpen()){out.warnings.append("SQLite 历史库不可用。");return out;}
    const QString gameClause=filter.exactGameKey.isEmpty()
        ? QString("(game_key LIKE ? ESCAPE '\\' OR game_name LIKE ? ESCAPE '\\')") : QString("game_key=?");
    const QString where=QString(" WHERE id %1 IN (SELECT id FROM benchmark_trash) AND ").arg(filter.trash?"":"NOT")+gameClause+QString(" AND configuration LIKE ? ESCAPE '\\' AND test_time_ms>=?")
        +(filter.group.isEmpty()?QString():QString(" AND id IN (SELECT session_id FROM benchmark_context WHERE group_name=?)"))
        +(filter.eligibleOnly?eligibleSummary:QString());
    auto pattern=[](QString v){v=v.toCaseFolded();v.replace("\\","\\\\").replace("%","\\%").replace("_","\\_");return "%"+v+"%";};
    auto bind=[&](QSqlQuery& q){
        if(filter.exactGameKey.isEmpty()) {
            const auto key=GameIdentity::key(filter.game);
            q.addBindValue(pattern(key.isEmpty()?filter.game:key));
            q.addBindValue(pattern(filter.game));
        } else q.addBindValue(GameIdentity::key(filter.exactGameKey));
        q.addBindValue(pattern(filter.configuration));q.addBindValue(filter.sinceMs);
        if(!filter.group.isEmpty())q.addBindValue(filter.group);
    };
    // COUNT 和 LIMIT 都只读摘要表，不选择大 BLOB；同一事务保证计数和页面一致。
    QSqlQuery version(database);
    if(!version.exec("PRAGMA data_version")||!version.next()){out.warnings.append(sqliteError(version.lastError()));return out;}
    const auto beforeVersion=version.value(0).toLongLong();version.finish();
    if(!database.transaction()){out.warnings.append(sqliteError(database.lastError()));return out;}
    // 先固定读取快照，再检查版本；若建立快照时发生外部提交，本次不复用或保存缓存。
    QSqlQuery snapshot(database);
    if(!snapshot.exec("SELECT id FROM benchmark_summaries LIMIT 1")){out.warnings.append(sqliteError(snapshot.lastError()));database.rollback();return out;}
    snapshot.next();snapshot.finish();
    if(!version.exec("PRAGMA data_version")||!version.next()){out.warnings.append(sqliteError(version.lastError()));database.rollback();return out;}
    const auto dataVersion=version.value(0).toLongLong();version.finish();
    QSqlQuery changes(database);
    if(!changes.exec("SELECT total_changes()")||!changes.next()){out.warnings.append(sqliteError(changes.lastError()));database.rollback();return out;}
    const auto totalChanges=changes.value(0).toLongLong();changes.finish();
    const bool sameFilter=filter.game==cursorQuery.game&&filter.configuration==cursorQuery.configuration
        &&filter.sinceMs==cursorQuery.sinceMs&&filter.trash==cursorQuery.trash
        &&filter.oldestFirst==cursorQuery.oldestFirst&&filter.eligibleOnly==cursorQuery.eligibleOnly&&filter.group==cursorQuery.group&&filter.exactGameKey==cursorQuery.exactGameKey;
    const bool validCache=sameFilter&&beforeVersion==dataVersion
        &&dataVersion==cursorDataVersion&&totalChanges==cursorChanges;
    if(!validCache)pagePositions.clear();
    if(validCache){out.total=cursorPage.total;out.usedCachedCount=true;}
    else {
        QSqlQuery count(database);count.prepare("SELECT COUNT(*) FROM benchmark_summaries"+where);bind(count);
        if(!count.exec()||!count.next()){out.warnings.append(sqliteError(count.lastError()));database.rollback();return out;}
        out.total=count.value(0).toInt();
    }
    out.page=qBound(0,filter.page,qMax(0,(out.total-1)/20));
    const int direction=out.page-cursorPage.page;
    const auto position=std::find_if(pagePositions.begin(),pagePositions.end(),[&](const auto& p){return p.page==out.page;});
    const bool revisit=validCache&&position!=pagePositions.end();
    const bool seek=validCache&&!revisit&&!cursorPage.rows.empty()&&std::abs(direction)==1;
    // 时间相同也用唯一ID打破平局；返回上一页时反向扫描后恢复显示顺序。
    const bool reverse=seek&&direction<0;
    const bool ascending=filter.oldestFirst!=reverse;
    QString seekWhere;
    const BenchmarkHistorySummary* anchor=nullptr;
    qint64 anchorTime=0;QString anchorId;
    if(revisit){
        anchorTime=position->time;anchorId=position->id;
        seekWhere=" AND test_time_ms "+QString(ascending?">=":"<=")+" ? AND (test_time_ms "+QString(ascending?">":"<")+" ? OR (test_time_ms=? AND id>=?))";
    }
    if(seek){
        anchor=direction>0?&cursorPage.rows.back():&cursorPage.rows.front();
        anchorTime=anchor->session.testTime.toMSecsSinceEpoch();anchorId=anchor->id;
        const QString timeOp=ascending?">":"<";
        const QString idOp=reverse?"<":">";
        // 显式时间范围让索引从锚点附近开始，避免 OR 条件退化为整段扫描。
        seekWhere=" AND test_time_ms "+QString(ascending?">=":"<=")+" ? AND (test_time_ms "+timeOp+" ? OR (test_time_ms=? AND id "+idOp+" ?))";
    }
    QSqlQuery rows(database);rows.setForwardOnly(true);
    rows.prepare("SELECT id,metadata FROM benchmark_summaries"+where+seekWhere
        +(ascending?" ORDER BY test_time_ms ASC,id":" ORDER BY test_time_ms DESC,id")
        +(reverse?" DESC":" ASC")+((seek||revisit)?" LIMIT 20":" LIMIT 20 OFFSET ?"));
    bind(rows);
    if(seek||revisit){rows.addBindValue(anchorTime);rows.addBindValue(anchorTime);rows.addBindValue(anchorTime);rows.addBindValue(anchorId);}
    else rows.addBindValue(out.page*20);
    if(!rows.exec()){out.warnings.append(sqliteError(rows.lastError()));database.rollback();return out;}
    while(rows.next())out.rows.push_back(BenchmarkSummary::row(rows.value(0).toString(),rows.value(1).toByteArray()));
    for(const auto& row:out.rows)out.contexts.insert(row.id,runContext(row.id));
    QSqlQuery groups(database);
    if(groups.exec("SELECT DISTINCT group_name FROM benchmark_context WHERE group_name<>'' AND session_id NOT IN (SELECT id FROM benchmark_trash) ORDER BY group_name LIMIT 200"))while(groups.next())out.groups.append(groups.value(0).toString());
    if(reverse)std::reverse(out.rows.begin(),out.rows.end());
    out.usedCursor=seek||revisit;out.usedPageAnchor=revisit;
    if(!database.commit())out.warnings.append(sqliteError(database.lastError()));
    if(out.warnings.isEmpty()&&beforeVersion==dataVersion){
        if(!out.rows.empty()){
            pagePositions.erase(std::remove_if(pagePositions.begin(),pagePositions.end(),[&](const auto& p){return p.page==out.page;}),pagePositions.end());
            const auto& first=out.rows.front();pagePositions.push_back({out.page,first.session.testTime.toMSecsSinceEpoch(),first.id});
            if(pagePositions.size()>MaximumPagePositions)pagePositions.erase(pagePositions.begin());
        }
        out.cachedPositions=static_cast<int>(pagePositions.size());
        cursorQuery=filter;cursorPage=out;cursorDataVersion=dataVersion;cursorChanges=totalChanges;
    } else {pagePositions.clear();cursorDataVersion=-1;cursorChanges=-1;}
    return out;
}

bool SqliteHistoryRepository::load(const QString& id,BenchmarkSession& s,QString* error) const
{
    if(error)error->clear();QSqlQuery q(database);q.prepare("SELECT payload FROM benchmark_sessions WHERE id=? AND id NOT IN (SELECT id FROM benchmark_trash)");q.addBindValue(id);
    BenchmarkSession loaded;
    if(!isOpen() || !q.exec()){
        if(error)*error=isOpen()?sqliteError(q.lastError()):QStringLiteral("SQLite 历史库不可用。");return false;
    }
    if(!q.next() || !BenchmarkJsonLoader().parse(q.value(0).toByteArray(),loaded) || BenchmarkHistoryStore::fingerprint(loaded)!=id) {
        if(error)*error="记录不存在、已移入回收站或完整数据校验失败。";return false;
    }
    s=std::move(loaded);return true;
}

QByteArray SqliteHistoryRepository::loadPayload(const QString& id,QString* error) const
{
    if(error)error->clear();QSqlQuery q(database);
    q.prepare("SELECT payload FROM benchmark_sessions WHERE id=? AND id NOT IN (SELECT id FROM benchmark_trash)");q.addBindValue(id);
    if(!isOpen()||!q.exec()){if(error)*error=isOpen()?sqliteError(q.lastError()):QStringLiteral("SQLite 历史库不可用。");return {};}
    if(!q.next()){if(error)*error="记录不存在或已删除。";return {};}
    return q.value(0).toByteArray();
}

BenchmarkSummaryList SqliteHistoryRepository::summaries(const QString& key,qint64 beforeMs,QString* error) const
{
    if(error)error->clear();
    BenchmarkSummaryList out;QSqlQuery q(database);q.setForwardOnly(true);
    q.prepare("SELECT id,metadata FROM benchmark_summaries WHERE "+QString(key.isEmpty()?"":"game_key=? AND ")+"test_time_ms<? AND id NOT IN (SELECT id FROM benchmark_trash) ORDER BY test_time_ms DESC,id");
    if(!key.isEmpty())q.addBindValue(key);q.addBindValue(beforeMs>0?beforeMs:std::numeric_limits<qint64>::max());
    if(!isOpen() || !q.exec()){if(error)*error=isOpen()?sqliteError(q.lastError()):QStringLiteral("SQLite 历史库不可用。");return out;}
    while(q.next())out.push_back(BenchmarkSummary::row(q.value(0).toString(),q.value(1).toByteArray()));
    if(q.lastError().isValid()&&error)*error=sqliteError(q.lastError());return out;
}

BenchmarkSummaryList SqliteHistoryRepository::byIds(const QStringList& ids,QString* error) const
{
    if(error)error->clear();
    BenchmarkSummaryList out;if(ids.isEmpty()||ids.size()>20){if(error)*error="请选择1至20条历史记录。";return out;}
    QStringList placeholders;for(const auto& id:ids)placeholders.append("?");
    QSqlQuery q(database);q.prepare("SELECT id,metadata FROM benchmark_summaries WHERE id IN ("+placeholders.join(',')+") AND id NOT IN (SELECT id FROM benchmark_trash) ORDER BY test_time_ms DESC,id");
    for(const auto& id:ids)q.addBindValue(id);
    if(!isOpen() || !q.exec()){if(error)*error=isOpen()?sqliteError(q.lastError()):QStringLiteral("SQLite 历史库不可用。");return out;}
    while(q.next())out.push_back(BenchmarkSummary::row(q.value(0).toString(),q.value(1).toByteArray()));
    if(q.lastError().isValid()&&error)*error=sqliteError(q.lastError());return out;
}
BenchmarkSummaryList SqliteHistoryRepository::overview(int& nativeCount,int& gameCount,int& eligibleCount,QString* error)
{
    nativeCount=gameCount=eligibleCount=0;if(error)error->clear();BenchmarkSummaryList out;
    if(!isOpen()){if(error)*error="SQLite 历史库不可用。";return out;}
    // 来源是展示分类，不是防篡改证明；JSON 只读取小型摘要表。
    const QString active=" FROM benchmark_summaries WHERE id NOT IN (SELECT id FROM benchmark_trash)";
    const QString native=" AND COALESCE(json_extract(metadata,'$.format.importedRecord'),0)=0 AND json_extract(metadata,'$.format.dataSource') IN ('presentmon','development-simulation')";
    if(!database.transaction()){if(error)*error=sqliteError(database.lastError());return out;}
    auto fail=[&](const QSqlQuery& q){if(error)*error=sqliteError(q.lastError());database.rollback();};
    QSqlQuery count(database);
    if(!count.exec("SELECT COUNT(*),COUNT(DISTINCT game_key)"+active+native)||!count.next()){fail(count);return out;}
    nativeCount=count.value(0).toInt();gameCount=count.value(1).toInt();
    if(!count.exec("SELECT COUNT(*)"+active+eligibleSummary)||!count.next()){fail(count);return out;}
    eligibleCount=count.value(0).toInt();
    QSqlQuery recent(database);
    // 窗口排序只处理摘要，输出最多五个不同游戏；同时间按指纹稳定排序。
    if(!recent.exec("SELECT id,metadata FROM (SELECT id,metadata,test_time_ms,ROW_NUMBER() OVER(PARTITION BY game_key ORDER BY test_time_ms DESC,id) AS rn"+active+native+") WHERE rn=1 ORDER BY test_time_ms DESC,id LIMIT 5")){fail(recent);return {};}
    while(recent.next())out.push_back(BenchmarkSummary::row(recent.value(0).toString(),recent.value(1).toByteArray()));
    if(recent.lastError().isValid()){fail(recent);return {};}
    if(!database.commit()){if(error)*error=sqliteError(database.lastError());database.rollback();return {};}
    return out;
}

BenchmarkHistorySummary SqliteHistoryRepository::latest(const QString& key,QString* error) const
{
    if(error)error->clear();
    QSqlQuery q(database);q.prepare("SELECT id,metadata FROM benchmark_summaries WHERE game_key=? AND id NOT IN (SELECT id FROM benchmark_trash) ORDER BY test_time_ms DESC,id LIMIT 1");q.addBindValue(key);
    if(!isOpen() || !q.exec()){if(error)*error=isOpen()?sqliteError(q.lastError()):QStringLiteral("SQLite 历史库不可用。");return {};}
    if(q.next())return BenchmarkSummary::row(q.value(0).toString(),q.value(1).toByteArray());
    if(q.lastError().isValid()&&error)*error=sqliteError(q.lastError());return {};
}

std::vector<BenchmarkSession> SqliteHistoryRepository::all(QStringList* warnings) const
{ return read(false, warnings); }
std::vector<BenchmarkSession> SqliteHistoryRepository::trash(QStringList* warnings) const
{ return read(true, warnings); }
bool SqliteHistoryRepository::isTrashed(const QString& id) const
{
    QSqlQuery q(database); q.prepare("SELECT 1 FROM benchmark_trash WHERE id=?"); q.addBindValue(id);
    return isOpen() && q.exec() && q.next();
}
bool SqliteHistoryRepository::setTrashed(const QString& id, bool trashed, QString* error)
{
    if(error) error->clear();
    QSqlQuery q(database);
    q.prepare(trashed ? "INSERT OR REPLACE INTO benchmark_trash SELECT id,? FROM benchmark_sessions WHERE id=?"
                     : "DELETE FROM benchmark_trash WHERE id=?");
    if(trashed) q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    q.addBindValue(id);
    if(!isOpen() || !q.exec() || q.numRowsAffected()!=1) {
        if(error) *error="记录不存在或回收站操作失败。"; return false;
    }
    return true;
}
std::vector<BenchmarkSession> SqliteHistoryRepository::read(bool trashed, QStringList* warnings,const QString& key,qint64 beforeMs) const
{
    if(warnings)warnings->clear();
    std::vector<BenchmarkSession> sessions;
    if(!isOpen()){if(warnings)warnings->append("SQLite 历史库不可用。");return sessions;}
    QSqlQuery query(database); query.setForwardOnly(true);
    query.prepare(QString("SELECT id,game_key,test_time_ms,payload FROM benchmark_sessions WHERE id %1 IN (SELECT id FROM benchmark_trash)").arg(trashed ? "" : "NOT")+(key.isEmpty()?QString():QString(" AND game_key=? AND test_time_ms<?"))+" ORDER BY test_time_ms DESC,id"+(key.isEmpty()?QStringLiteral(" LIMIT 201"):QString()));
    if(!key.isEmpty()){query.addBindValue(key);query.addBindValue(beforeMs);}
    if(!query.exec()){
        if(warnings)warnings->append(sqliteError(query.lastError()));return sessions;}
    std::size_t retainedFrames=0;
    while(query.next()){
        // 旧 Widgets/学习入口只提供有界完整快照；正式 Quick 历史使用 SQL 摘要分页。
        if(key.isEmpty()&&sessions.size()>=200){if(warnings)warnings->append("旧历史入口最多读取200条，请在正式历史分页中选择更早记录。");break;}
        BenchmarkSession s;
        if(BenchmarkJsonLoader().parse(query.value(3).toByteArray(),s)
            && BenchmarkHistoryStore::fingerprint(s)==query.value(0).toString()
            && BenchmarkHistoryStore::gameKey(s.gameName)==query.value(1).toString()
            && s.testTime.toMSecsSinceEpoch()==query.value(2).toLongLong() && !s.frames.empty())
            {
                if(key.isEmpty()&&retainedFrames+s.frames.size()>1000000){if(warnings)warnings->append("旧历史完整快照达到100万帧预算，请使用正式历史分页。");break;}
                retainedFrames+=s.frames.size();sessions.push_back(std::move(s));
            }
        else if(warnings)warnings->append("跳过不一致的 SQLite 历史记录。");
    }
    if(query.lastError().isValid()&&warnings)warnings->append(sqliteError(query.lastError()));
    return sessions;
}

std::vector<BenchmarkSession> SqliteHistoryRepository::previous(const BenchmarkSession& current,QStringList* warnings) const
{
    const auto key=BenchmarkHistoryStore::gameKey(current.gameName);
    if(key.isEmpty())return {};
    auto sessions=read(false,warnings,key,current.testTime.toMSecsSinceEpoch());
    const auto currentId=BenchmarkHistoryStore::fingerprint(current);
    sessions.erase(std::remove_if(sessions.begin(),sessions.end(),[&](const auto& s){
        return key.isEmpty() || BenchmarkHistoryStore::gameKey(s.gameName)!=key || s.testTime>=current.testTime
            || BenchmarkHistoryStore::fingerprint(s)==currentId;
    }),sessions.end());
    return sessions;
}

QVariantMap SqliteHistoryRepository::runContext(const QString& id,QString* error) const
{
    QSqlQuery q(database);q.prepare("SELECT group_name,notes,events FROM benchmark_context WHERE session_id=?");q.addBindValue(id);
    if(!q.exec()){if(error)*error=sqliteError(q.lastError());return {};}
    if(!q.next())return BenchmarkRunContext::normalized({});
    return BenchmarkRunContext::normalized({{"group",q.value(0)},{"notes",q.value(1)},
        {"events",QJsonDocument::fromJson(q.value(2).toByteArray()).toVariant()}});
}
bool SqliteHistoryRepository::updateNotes(const QString& id,const QString& group,const QString& notes,QString* error)
{
    if(group.size()>80||notes.size()>4000){if(error)*error="分组最多80字，备注最多4000字。";return false;}
    QSqlQuery q(database);
    q.prepare("INSERT INTO benchmark_context(session_id,group_name,notes,events) SELECT id,?,?, '[]' FROM benchmark_sessions WHERE id=? AND id NOT IN (SELECT id FROM benchmark_trash) ON CONFLICT(session_id) DO UPDATE SET group_name=excluded.group_name,notes=excluded.notes");
    const auto clean=BenchmarkRunContext::normalized({{"group",group},{"notes",notes}});
    q.addBindValue(clean.value("group"));q.addBindValue(clean.value("notes"));q.addBindValue(id);
    if(!q.exec()||q.numRowsAffected()!=1){if(error)*error=q.lastError().isValid()?sqliteError(q.lastError()):QString("记录不存在或已删除，备注未保存。");return false;}
    return true;
}
QVariantMap SqliteHistoryRepository::groupStatistics(const QString& game,const QString& group,QString* error) const
{
    if(group.isEmpty())return {};
    QSqlQuery q(database);
    q.prepare("SELECT COUNT(*),AVG(json_extract(metadata,'$.result.averageFps')),MIN(json_extract(metadata,'$.result.averageFps')),MAX(json_extract(metadata,'$.result.averageFps')),AVG(json_extract(metadata,'$.result.averageFps')*json_extract(metadata,'$.result.averageFps')),AVG(json_extract(metadata,'$.result.onePercentLowFps')),AVG(json_extract(metadata,'$.result.zeroPointOnePercentLowFps')) FROM benchmark_summaries WHERE game_key=? AND id IN (SELECT session_id FROM benchmark_context WHERE group_name=?) AND id NOT IN (SELECT id FROM benchmark_trash)");
    q.addBindValue(BenchmarkHistoryStore::gameKey(game));q.addBindValue(group);
    if(!q.exec()||!q.next()){if(error)*error=sqliteError(q.lastError());return {};}
    const double mean=q.value(1).toDouble(),sd=std::sqrt(std::max(0.0,q.value(4).toDouble()-mean*mean));
    return {{"group",group},{"count",q.value(0)},{"fps",mean},{"minimum",q.value(2)},{"maximum",q.value(3)},
        {"standardDeviation",sd},{"variation",mean>0?100*sd/mean:0},{"low",q.value(5)},{"zeroLow",q.value(6)}};
}
