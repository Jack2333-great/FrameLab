#include "core/MySqlHistoryWorker.h"
#include "core/MySqlHistoryRepository.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/benchmarkanalyzer.h"
#include "core/SqliteHistoryRepository.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QSqlError>
#include <functional>
#include <iostream>

// 事件循环继续运行时等待条件；不阻塞 GUI/调用者线程。
bool until(const std::function<bool()>& predicate,int timeout=8000)
{
    QElapsedTimer t; t.start();
    while(!predicate() && t.elapsed()<timeout) { QCoreApplication::processEvents(); QThread::msleep(3); }
    return predicate();
}
BenchmarkSession workerFixture(int day,double ms=20)
{
    BenchmarkSession s;
    s.gameName="线程验证游戏"; s.resolution="1920x1080"; s.graphicsPreset="High";
    s.cpuName="CPU"; s.gpuName="GPU"; s.rayTracingPreset="Off";
    s.upscalingMethod="Off"; s.upscalingQualityMode="Off";
    s.testTime=QDateTime::fromString(QString("2026-09-%1T12:00:00.000Z").arg(day),Qt::ISODateWithMs);
    s.frames={{0,ms},{1,ms}}; s.result=BenchmarkAnalyzer().analyze(s.frames); return s;
}
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv); app.setApplicationName("QtRealtimePerformanceMonitor");
    std::cout << std::unitbuf;
    int failures=0;
    auto check=[&](bool ok,const char* name) { std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n'; if(!ok)++failures; };
    {
        MySqlHistoryWorker worker(true);
        bool failed=false,callbackOnOwner=false,saved=false;
        QObject::connect(&worker,&MySqlHistoryWorker::connectionFinished,&app,[&](quint64,bool ok,bool,const QString&) {
            failed=!ok; callbackOnOwner=QThread::currentThread()==app.thread();
        });
        MySqlConnectionSettings invalid; invalid.database="not-the-project";
        QElapsedTimer call; call.start(); worker.connectDatabase(invalid);
        check(call.elapsed()<100,"connection submission returns immediately");
        check(until([&]{return failed;}) && callbackOnOwner && !worker.isConnected(),"failed connection delivered on owner thread");
        QObject::connect(&worker,&MySqlHistoryWorker::saveFinished,&app,[&](bool ok,const QString& error) { saved=!ok&&!error.isEmpty(); });
        worker.save(workerFixture(10));
        check(until([&]{return saved;}),"disconnected save failure reported");
        worker.shutdown(); worker.shutdown();
        check(until([&]{return worker.isStopped();}) && worker.connectDatabase(invalid)==0,"idempotent shutdown rejects later work");
    }
    // 析构兜底也不能留下 QThread 或 SQL 句柄。
    for(int i=0;i<8;++i) { MySqlHistoryWorker temporary(true); }
    check(true,"repeated immediate destruction completes safely");
    {
        QTemporaryDir temporary;const auto path=temporary.filePath("bounded.sqlite");
        auto longSession=workerFixture(10);longSession.frames.assign(120000,{0,16.7});longSession.result=BenchmarkAnalyzer().analyze(longSession.frames);
        auto latest=workerFixture(11);latest.gameName="Latest selection";
        SqliteHistoryRepository seed;check(seed.open(path)&&seed.save(longSession)&&seed.save(latest),"seed long-record worker fixture");seed.close();
        MySqlHistoryWorker worker(false,nullptr,path);bool ready=false;
        QObject::connect(&worker,&MySqlHistoryWorker::localStorageReady,&app,[&](bool ok,int,int,const QString&){ready=ok;});check(until([&]{return ready;}),"background local initialization");
        int pageCallbacks=0,reportCallbacks=0,ticks=0;quint64 lastPage=0,lastReport=0;BenchmarkHistoryPage page;QVariantMap report;QString error;
        QObject::connect(&worker,&MySqlHistoryWorker::pageReady,&app,[&](quint64 id,const BenchmarkHistoryPage& p){++pageCallbacks;lastPage=id;page=p;});
        QObject::connect(&worker,&MySqlHistoryWorker::reportReady,&app,[&](quint64 id,const QVariantMap& p,const QString& e){++reportCallbacks;lastReport=id;report=p;error=e;});
        QTimer pulse;pulse.setInterval(2);QObject::connect(&pulse,&QTimer::timeout,&app,[&]{++ticks;});pulse.start();
        quint64 requestedPage=0;for(int i=0;i<200;++i){BenchmarkHistoryQuery q;q.game=i==199?"Latest":"线程";requestedPage=worker.page(q);}
        check(until([&]{return lastPage==requestedPage;})&&pageCallbacks==1&&page.total==1&&page.rows.front().session.frames.empty(),"200 page requests coalesce and only newest summary is delivered");
        const auto longId=BenchmarkHistoryStore::fingerprint(longSession),latestId=BenchmarkHistoryStore::fingerprint(latest);
        QElapsedTimer submission;submission.start();quint64 requestedReport=0;
        for(int i=0;i<200;++i)requestedReport=worker.report({i==199?latestId:longId});
        check(submission.elapsed()<100,"long-report submissions do not run analysis on caller thread");
        check(until([&]{return lastReport==requestedReport;})&&reportCallbacks==1&&error.isEmpty()&&report.value("game")==latest.gameName,"200 report requests cannot overwrite latest selection");
        const int before=ticks;requestedReport=worker.report({longId});
        check(until([&]{return lastReport==requestedReport;})&&ticks>before&&report.value("frames").toInt()==120000,"caller heartbeat continues during full long-record parsing and analysis");
        requestedReport=worker.report({latestId,longId});check(until([&]{return lastReport==requestedReport;})&&!error.isEmpty()&&report.isEmpty(),"different-game comparison fails without showing cached old report");
        requestedReport=worker.report({longId});check(until([&]{return lastReport==requestedReport;})&&error.isEmpty(),"open report before trash regression");
        bool trashDone=false;QObject::connect(&worker,&MySqlHistoryWorker::trashChanged,&app,[&](bool ok,const QString&){trashDone=ok;});
        worker.setTrashed(longId,true);check(until([&]{return trashDone;}),"trash cached report record");
        requestedReport=worker.report({longId});check(until([&]{return lastReport==requestedReport;})&&!error.isEmpty()&&report.isEmpty(),"cached report cannot reopen deleted record");
        trashDone=false;worker.setTrashed(longId,false);check(until([&]{return trashDone;}),"restore cached report record");
        requestedReport=worker.report({longId});check(until([&]{return lastReport==requestedReport;})&&error.isEmpty()&&!report.isEmpty(),"restored report revalidates original data");
        SqliteHistoryRepository external;
        check(external.open(path)&&external.setTrashed(longId,true),"independent connection trashes cached record");external.close();
        requestedReport=worker.report({longId});check(until([&]{return lastReport==requestedReport;})&&!error.isEmpty()&&report.isEmpty(),"external deletion checked even without local dirty flag");
        trashDone=false;worker.setTrashed(longId,false);check(until([&]{return trashDone;}),"restore after external deletion");
        requestedReport=worker.report({},0,0,std::make_shared<const BenchmarkSession>(longSession));
        check(until([&]{return lastReport==requestedReport;})&&error.isEmpty(),"completed immutable report opened");
        bool savedCompleted=false;QObject::connect(&worker,&MySqlHistoryWorker::saveFinished,&app,[&](bool ok,const QString&){savedCompleted=ok;});
        worker.save(longSession);check(until([&]{return savedCompleted;}),"completed report saved asynchronously");
        requestedReport=worker.report({},0,5);
        check(until([&]{return lastReport==requestedReport;})&&error.isEmpty()&&report.value("frames").toInt()==120000,
            "save invalidation preserves completed report frames for zoom");
        bool browsed=false,overviewed=false;quint64 requestedBrowse=0,requestedOverview=0;
        QObject::connect(&worker,&MySqlHistoryWorker::browseReady,&app,
            [&](quint64 id,const BenchmarkSessionList& rows,const QStringList&){browsed=id==requestedBrowse&&rows.size()==2;});
        QObject::connect(&worker,&MySqlHistoryWorker::overviewReady,&app,
            [&](quint64 id,const BenchmarkSessionList& rows,int,int tests,int games){overviewed=id==requestedOverview&&rows.empty()&&tests==0&&games==0;});
        for(int i=0;i<200;++i)requestedBrowse=worker.browse({});
        requestedOverview=worker.overview();
        check(until([&]{return browsed&&overviewed;}),"browse mailbox is bounded and independent from home overview");
        worker.report({longId});worker.shutdown();check(until([&]{return worker.isStopped();}),"shutdown drains active task safely and drops superseded work");
    }
    if(!app.arguments().contains("--live")) return failures?1:0;
    MySqlConnectionSettings settings;
    if(!MySqlConnectionSettings::loadProtected(settings)) { std::cerr<<"FAIL project credentials missing\n"; return 1; }
    auto control=QSqlDatabase::addDatabase("QMYSQL","worker-validation-control");
    control.setHostName(settings.host); control.setPort(settings.port); control.setDatabaseName("frame_lab");
    if(!control.open(settings.user,settings.password)) return 1;
    auto exec=[&](const QString& sql) { QSqlQuery q(control); return q.exec(sql); };
    auto count=[&] { QSqlQuery q(control); return q.exec("SELECT COUNT(*) FROM frame_sessions_validation")&&q.next()?q.value(0).toInt():-1; };
    check(exec("DELETE FROM frame_sessions_validation"),"clean validation-only table");
    QTemporaryDir temporary;
    auto old=workerFixture(10),last=workerFixture(11,10),current=workerFixture(12,8);
    BenchmarkHistoryStore local(temporary.filePath("history")); check(local.save(old)&&local.save(last),"sync fixtures");
    {
        MySqlHistoryWorker worker(true,nullptr,temporary.filePath("worker.sqlite"),local.directory());
        int connectionCount=0,saveCount=0,syncCount=0,progress=0;
        bool lastConnectionOk=false,retained=false,historyDone=false;
        BenchmarkSessionList history;
        QObject::connect(&worker,&MySqlHistoryWorker::connectionFinished,&app,[&](quint64,bool ok,bool existing,const QString&) { ++connectionCount;lastConnectionOk=ok;retained=existing; });
        QObject::connect(&worker,&MySqlHistoryWorker::saveFinished,&app,[&](bool ok,const QString&) { if(ok)++saveCount; });
        QObject::connect(&worker,&MySqlHistoryWorker::syncProgress,&app,[&](int done,int) { progress=done; });
        QObject::connect(&worker,&MySqlHistoryWorker::syncFinished,&app,[&](int,int,bool) { ++syncCount; });
        QObject::connect(&worker,&MySqlHistoryWorker::historyReady,&app,[&](quint64 revision,const BenchmarkSessionList& result,const QStringList&) {
            historyDone=revision==123; history=result;
        });
        worker.connectDatabase(settings);
        check(until([&]{return connectionCount==1;}) && lastConnectionOk && worker.isConnected(),"background actual login");
        worker.synchronize(local.directory());
        check(until([&]{return syncCount==1;}) && progress==2 && count()==2,"chunked background synchronization with progress");
        worker.synchronize(local.directory());
        check(until([&]{return syncCount==2;}) && count()==2,"repeat synchronization stays idempotent");
        // 列表既包含数据库独有记录，也合并本地副本，不能按来源重复显示。
        bool browseDone=false;
        BenchmarkSessionList catalog;
        QObject::connect(&worker,&MySqlHistoryWorker::browseReady,&app,
            [&](quint64,const BenchmarkSessionList& result,const QStringList&) { catalog=result; browseDone=true; });
        worker.browse(local.directory());
        check(until([&]{return browseDone;}) && catalog.size()==2,"browser merges local and SQL duplicates");
        browseDone=false; worker.browse(temporary.filePath("no-local-files"));
        check(until([&]{return browseDone;}) && catalog.size()==2 && catalog.front().testTime==last.testTime,"browser loads SQL-only snapshots newest first");
        worker.previous(current,123);
        check(until([&]{return historyDone;}) && history.size()==2 && history.front().testTime==last.testTime,"asynchronous history tagged by revision");
        auto wrong=settings; wrong.password="intentionally-wrong-test-password";
        worker.connectDatabase(wrong);
        check(until([&]{return connectionCount==2;}) && !lastConnectionOk && retained && worker.isConnected(),"bad replacement preserves original connection");
        // 控制连接持有同一行锁，让后台真实保存变慢；不改服务或全局设置。
        check(control.transaction(),"begin validation row lock");
        { QSqlQuery lock(control); check(lock.exec("SELECT id FROM frame_sessions_validation FOR UPDATE"),"lock validation rows"); }
        int heartbeats=0;
        QTimer heartbeat; heartbeat.setInterval(10);
        QObject::connect(&heartbeat,&QTimer::timeout,&app,[&]{++heartbeats;}); heartbeat.start();
        QTimer::singleShot(400,&app,[&]{control.rollback();});
        worker.save(old);
        check(until([&]{return saveCount==1;}) && heartbeats>15,"UI timer keeps ticking during real blocked SQL");
        heartbeat.stop();
        auto copied=current;
        worker.save(copied); copied.frames.clear();
        // 关闭立刻请求，已排队的保存仍必须完成。
        worker.shutdown();
        check(until([&]{return worker.isStopped();}) && saveCount==2 && count()==3,"shutdown drains accepted immutable save");
    }
    {
        MySqlHistoryWorker worker(true);
        bool connected=false,cancelled=false;
        QObject::connect(&worker,&MySqlHistoryWorker::connectionFinished,&app,[&](quint64,bool ok,bool,const QString&){connected=ok;});
        QObject::connect(&worker,&MySqlHistoryWorker::syncFinished,&app,[&](int,int,bool stopped){cancelled=stopped;});
        worker.connectDatabase(settings); check(until([&]{return connected;}),"second worker login");
        worker.synchronize(local.directory()); worker.shutdown();
        check(until([&]{return worker.isStopped();}) && cancelled,"shutdown cancels batch remainder safely");
    }
    check(exec("DELETE FROM frame_sessions_validation"),"remove only validation rows");
    control.close();control=QSqlDatabase();QSqlDatabase::removeDatabase("worker-validation-control");
    return failures?1:0;
}
