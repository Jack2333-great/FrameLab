#include "core/SqliteHistoryRepository.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/benchmarkanalyzer.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QFileInfo>
#include <iostream>
#include <algorithm>

BenchmarkSession fixture(const QString& game,int day,double frameTime)
{
    BenchmarkSession s;
    s.gameName=game; s.resolution="2560x1440"; s.graphicsPreset="Ultra";
    s.cpuName="CPU"; s.gpuName="GPU"; s.rayTracingPreset="High";
    s.upscalingMethod="DLSS"; s.upscalingQualityMode="Quality";
    s.savedGameSettings={{"MSAA","4×"},{"来源文件","fixture-video.txt"}};
    s.testTime=QDateTime::fromString(QString("2026-09-%1T12:00:00.123Z").arg(day),Qt::ISODateWithMs);
    s.frames={{0,frameTime},{1,frameTime}}; s.result=BenchmarkAnalyzer().analyze(s.frames);
    return s;
}
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
    std::cout<<std::unitbuf;
    int failures=0;
    auto check=[&](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';if(!ok)++failures;};
    QTemporaryDir temporary;
    const auto path=temporary.filePath("nested/frame-lab.sqlite");
    SqliteHistoryRepository repository;
    QString error;
    check(repository.open(path,&error)&&QFileInfo::exists(path),"creates self-contained SQLite database");
    const auto old=fixture("测试游戏",10,20),last=fixture("测试游戏",11,10),other=fixture("其他游戏",11,15);
    check(repository.save(old)&&repository.save(last)&&repository.save(other),"saves complete sessions");
    check(repository.save(last)&&repository.all().size()==3,"content fingerprint makes repeat save idempotent");
    auto trustFixture=fixture("来源优先级游戏",14,12);
    trustFixture.dataSource=BenchmarkDataSource::PresentMon;
    trustFixture.formatVersion=BenchmarkFormat::CurrentSchemaVersion;
    trustFixture.clientVersion=BenchmarkFormat::ClientVersion;
    trustFixture.analyzerVersion=BenchmarkFormat::AnalyzerVersion;
    auto importedFixture=trustFixture; importedFixture.importedRecord=true;
    check(repository.save(importedFixture)&&repository.save(trustFixture),"local capture replaces lower-trust imported duplicate");
    check(repository.save(importedFixture),"later import cannot overwrite local capture");
    const auto allWithTrust=repository.all();
    const auto trusted=std::find_if(allWithTrust.begin(),allWithTrust.end(),[](const auto& s){return s.gameName=="来源优先级游戏";});
    check(trusted!=allWithTrust.end()&&!trusted->importedRecord&&canEnterLeaderboardValidation(*trusted),"SQLite preserves highest-trust duplicate");
    auto current=fixture("测试游戏",12,8);
    auto history=repository.previous(current);
    check(history.size()==2&&history.front().testTime==last.testTime,"same-game earlier records newest first");
    check(BenchmarkHistoryStore::fingerprint(history.back())==BenchmarkHistoryStore::fingerprint(old)
          && history.back().frames.size()==2,"full payload roundtrip");
    check(history.back().savedGameSettings==old.savedGameSettings,
          "SQLite complete payload retains the saved game settings snapshot");
    BenchmarkHistoryQuery configurationQuery;configurationQuery.game="测试游戏";
    const auto configurationPage=repository.page(configurationQuery);
    check(configurationPage.rows.size()==2 && configurationPage.rows.front().session.savedGameSettings==last.savedGameSettings,
          "paged history summaries retain configuration options without loading raw frames");
    auto invalid=current; invalid.frames.clear();
    check(!repository.save(invalid,&error)&&!error.isEmpty(),"invalid session rejected");
    repository.close();
    check(repository.open(path)&&repository.all().size()==4,"database survives reopen");
    const auto deletedId=BenchmarkHistoryStore::fingerprint(last);
    check(repository.setTrashed(deletedId,true)&&repository.all().size()==3&&repository.trash().size()==1,"soft delete retains original payload");
    check(repository.save(last)&&repository.all().size()==3,"repeat migration cannot resurrect deleted record");
    repository.close();
    check(repository.open(path)&&repository.isTrashed(deletedId),"trash survives restart");
    check(repository.setTrashed(deletedId,false)&&repository.all().size()==4&&repository.trash().empty(),"undo restores complete session");
    check(!repository.setTrashed("missing",true,&error),"missing record cannot create orphan tombstone");
    const QString connection="sqlite-corruption-fixture";
    repository.close();
    { auto db=QSqlDatabase::addDatabase("QSQLITE",connection); db.setDatabaseName(path); check(db.open(),"open corruption fixture");
      QSqlQuery query(db); check(query.exec("UPDATE benchmark_sessions SET payload='{}' WHERE game_key='测试游戏'"),"create inconsistent rows"); db.close(); }
    QSqlDatabase::removeDatabase(connection);
    check(repository.open(path),"reopen after external fixture");
    QStringList warnings;
    check(repository.all(&warnings).size()==2&&warnings.size()==2,"corrupt payloads skipped with diagnostics");
    BenchmarkHistoryQuery cachedQuery;cachedQuery.game="测试游戏";
    const auto cached=repository.page(cachedQuery);
    BenchmarkSession lazy;
    check(cached.total==0,"external payload changes invalidate cached summaries");
    check(!repository.load(deletedId,lazy,&error),"opening corrupted full record reports validation failure");
    repository.close();
    QFile future(path); check(future.open(QIODevice::ReadWrite),"database file remains user-copyable"); future.close();
    // 大库分页只生成最多20个摘要对象；旧表回填可重复执行。
    check(repository.open(temporary.filePath("paged.sqlite")),"open large history fixture");
    for(int i=0;i<1200;++i){auto s=last;s.testTime=s.testTime.addMSecs(i);check(repository.save(s),"insert paging fixture");}
    BenchmarkHistoryQuery query;query.page=59;
    const auto page=repository.page(query);check(page.total==1200&&page.rows.size()==20&&page.page==59,"SQL pagination reaches last large-database page");
    check(std::all_of(page.rows.begin(),page.rows.end(),[](const auto& row){return row.session.frames.empty();}),"all page rows exclude raw frame vectors");
    query.page=58;const auto previousPage=repository.page(query);
    check(previousPage.usedCursor&&previousPage.rows.size()==20,"deep previous page uses cursor");
    check(previousPage.usedCachedCount,"unchanged database avoids repeated COUNT");
    query.page=59;const auto nextPage=repository.page(query);
    check(nextPage.usedCursor&&nextPage.rows.front().id==page.rows.front().id&&nextPage.rows.back().id==page.rows.back().id,"deep forward cursor preserves order and identities");
    check(nextPage.usedPageAnchor&&nextPage.usedCachedCount,"revisited deep page uses remembered position and count");
    query.oldestFirst=true;query.page=0;const auto oldest=repository.page(query);
    check(!oldest.usedCursor,"changed sort invalidates cursor");
    query.page=1;check(repository.page(query).usedCursor,"ascending next page uses cursor");
    query.page=0;const auto oldestAgain=repository.page(query);
    check(oldestAgain.usedCursor&&oldestAgain.rows.front().id==oldest.rows.front().id,"ascending previous page restores original order");
    query.oldestFirst=false;
    query.page=999;check(repository.page(query).page==59,"page index clamps after database count");
    for(int i=0;i<24;++i){query.page=i;const auto visited=repository.page(query);check(visited.cachedPositions<=16&&visited.usedCachedCount,"position cache is bounded and reuses count");}
    query.page=0;const auto evicted=repository.page(query);
    check(!evicted.usedPageAnchor&&!evicted.usedCursor&&evicted.usedCachedCount,"evicted far page safely falls back to OFFSET without recount");
    query.page=23;check(repository.page(query).usedPageAnchor,"recent far page jumps directly to cached anchor");
    query.game="%";check(repository.page(query).total==0,"literal percent cannot act as SQL wildcard");
    const auto emptyCached=repository.page(query);
    check(emptyCached.total==0&&emptyCached.rows.empty()&&emptyCached.usedCachedCount,"empty result count can be cached safely");
    query.game="测试";query.configuration="Ultra";query.page=0;check(repository.page(query).total==1200,"SQL game and configuration filter");
    query.sinceMs=last.testTime.addMSecs(1190).toMSecsSinceEpoch();check(repository.page(query).total==10,"SQL date filter");
    const auto first=repository.latest(BenchmarkHistoryStore::gameKey(last.gameName));
    int nativeCount=0,gameCount=0,eligibleCount=0;
    const auto overview=repository.overview(nativeCount,gameCount,eligibleCount,&error);
    check(overview.size()<=5&&std::all_of(overview.begin(),overview.end(),[](const auto& row){return row.session.frames.empty();}),"home overview bounds rows and excludes raw frames");
    check(!first.id.isEmpty()&&repository.load(first.id,lazy)&&lazy.frames.size()==2,"full data loaded only by selected id");
    repository.close();
    {auto db=QSqlDatabase::addDatabase("QSQLITE","summary-migration");db.setDatabaseName(temporary.filePath("paged.sqlite"));db.open();QSqlQuery q(db);q.exec("DROP TABLE benchmark_summaries");db.close();}
    QSqlDatabase::removeDatabase("summary-migration");
    check(repository.open(temporary.filePath("paged.sqlite"),&error,true)&&repository.page({}).total==0,"deferred migration opens without blocking full backfill");
    QString cursor;int migrated=0,count=0;
    do {count=repository.backfillSummaries(cursor,8,&error);migrated+=qMax(0,count);}while(count==8);
    check(migrated==1200&&error.isEmpty()&&repository.page({}).total==1200,"chunked old-schema backfill without data loss");
    repository.close();
    check(repository.summaries({},0,&error).empty()&&!error.isEmpty(),"SQL failure is not silently empty history");
    const auto aliasesPath=temporary.filePath("aliases.sqlite");
    const auto chinese=fixture("反恐精英：全球攻势",10,16),english=fixture("Counter-Strike 2",11,17);
    const auto chineseId=BenchmarkHistoryStore::fingerprint(chinese);
    check(repository.open(aliasesPath)&&repository.save(chinese)&&repository.save(english),"save two CS2 display names");
    repository.close();
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE","legacy-game-keys");db.setDatabaseName(aliasesPath);db.open();
        QSqlQuery legacy(db);
        for(const auto& table:{"benchmark_sessions","benchmark_summaries"}) {
            legacy.prepare(QString("UPDATE %1 SET game_key=? WHERE id=?").arg(table));
            legacy.addBindValue(chinese.gameName);legacy.addBindValue(chineseId);
            check(legacy.exec(),"fixture stores a legacy localized key");
        }
    }
    QSqlDatabase::removeDatabase("legacy-game-keys");
    BenchmarkHistoryQuery aliases;aliases.exactGameKey="CS2";
    check(repository.open(aliasesPath)&&repository.page(aliases).total==2,"legacy and current CS2 keys merge on reopen");
    check(repository.load(chineseId,lazy)&&lazy.gameName==chinese.gameName&&repository.previous(english).size()==1,
          "migration preserves old report ID and title and enables comparisons");
    repository.close();
    // 同一时间的多条记录必须按ID稳定分页，不能重复或遗漏。
    check(repository.open(temporary.filePath("tied.sqlite")),"open tied cursor fixture");
    for(int i=0;i<45;++i){auto s=last;s.gameName="Tie";s.graphicsPreset=QString::number(i);check(repository.save(s),"insert tied fixture");}
    BenchmarkHistoryQuery tied;tied.game="Tie";
    const auto firstTied=repository.page(tied);
    tied.page=1;const auto secondTied=repository.page(tied);
    check(secondTied.usedCursor&&secondTied.rows.size()==20,"equal timestamps use ID cursor");
    tied.page=0;const auto restored=repository.page(tied);
    check(restored.usedCursor&&restored.rows.front().id==firstTied.rows.front().id&&restored.rows.back().id==firstTied.rows.back().id,"tied reverse seek restores page");
    tied.game="tie";tied.page=1;const auto offsetReference=repository.page(tied);
    check(!offsetReference.usedCursor&&offsetReference.rows.front().id==secondTied.rows.front().id&&offsetReference.rows.back().id==secondTied.rows.back().id,"cursor matches independent OFFSET reference");
    const auto mutateId=firstTied.rows.front().id;
    check(repository.setTrashed(mutateId,true)&&repository.setTrashed(mutateId,false),"same-count mutation fixture");
    tied.page=2;const auto localChanged=repository.page(tied);
    check(!localChanged.usedCursor&&!localChanged.usedCachedCount&&!localChanged.usedPageAnchor,"local writes invalidate all caches even with unchanged count");
    {auto db=QSqlDatabase::addDatabase("QSQLITE","cursor-external");db.setDatabaseName(repository.filePath());db.open();QSqlQuery q(db);check(q.exec("UPDATE benchmark_summaries SET game_name=game_name || ' '"),"external write fixture");db.close();}
    QSqlDatabase::removeDatabase("cursor-external");
    tied.page=1;const auto externalChanged=repository.page(tied);
    check(!externalChanged.usedCursor&&!externalChanged.usedCachedCount&&!externalChanged.usedPageAnchor,"external commits invalidate count and positions");
    auto added=last;added.gameName="Tie";added.graphicsPreset="new cache fixture";
    check(repository.save(added),"add record after cached page");
    const auto afterAdd=repository.page(tied);check(afterAdd.total==46&&!afterAdd.usedCachedCount,"insertion refreshes cached total");
    check(repository.setTrashed(BenchmarkHistoryStore::fingerprint(added),true),"trash added cache fixture");
    const auto afterTrash=repository.page(tied);check(afterTrash.total==45&&!afterTrash.usedCachedCount,"trash refreshes cached total");
    check(repository.setTrashed(BenchmarkHistoryStore::fingerprint(added),false),"restore added cache fixture");
    const auto afterRestore=repository.page(tied);check(afterRestore.total==46&&!afterRestore.usedCachedCount,"restore refreshes cached total");
    repository.close();
    check(repository.open(temporary.filePath("tied.sqlite")),"reopen cached database");
    check(!repository.page(tied).usedCachedCount,"reopening clears cached count and anchors");repository.close();
    return failures?1:0;
}
