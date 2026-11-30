#include "MySqlHistoryWorker.h"
#include "MySqlHistoryRepository.h"
#include "BenchmarkJsonLoader.h"
#include "BenchmarkJsonExporter.h"
#include "BenchmarkHistoryStore.h"
#include "SqliteHistoryRepository.h"
#include "BenchmarkReport.h"
#include "BenchmarkOverlayReport.h"
#include "BenchmarkRunContext.h"
#include "BenchmarkProtocol.h"
#include <QHash>
#include <algorithm>
#include <QDir>
#include <QTimer>
#include <QRunnable>

struct MySqlHistoryWorker::State
{
    bool validation;
    std::unique_ptr<MySqlHistoryRepository> repository;
    std::unique_ptr<SqliteHistoryRepository> localRepository;
    quint64 syncGeneration = 0;
    QString directory;
    QStringList files;
    int processed = 0, imported = 0, skipped = 0;
    bool syncing = false;
    std::shared_ptr<const BenchmarkSession> reportSession;
    BenchmarkSummaryList reportHistory;
    QStringList reportIds;
    bool reportDirty = false;
    QVariantMap reportContext;
    QString migrationCursor,legacyDirectory;
    QStringList migrationFiles;
    int migrationIndex=0,migrationImported=0,migrationSkipped=0;
    bool summaryBackfillDone=false;
};

MySqlHistoryWorker::MySqlHistoryWorker(bool validationTable, QObject* parent,
        const QString& sqlitePath,const QString& legacyJsonDirectory)
    : QObject(parent), state(std::make_unique<State>()), context(new QObject)
{
    setObjectName("historyDatabaseWorker");
    reportPool.setMaxThreadCount(1);
    initializingLocal=!sqlitePath.isEmpty();
    localConfigured=initializingLocal;
    if(initializingLocal){
        previousMailbox.pause();browseMailbox.pause();configurationMailbox.pause();overviewMailbox.pause();
    }
    state->validation = validationTable;
    context->moveToThread(&databaseThread);
    databaseThread.setObjectName("FrameLabDatabaseThread");
    connect(&databaseThread, &QThread::finished, context, &QObject::deleteLater);
    connect(&databaseThread, &QThread::finished, this, [this] {
        connected = false; databaseFinished = true;
        if(!reportActive&&!loadActive){stoppedFlag = true; emit stopped();}
    });
    databaseThread.start();
    if (!sqlitePath.isEmpty()) {
        QMetaObject::invokeMethod(this->context,[this,sqlitePath,legacyJsonDirectory] {
            QString error;
            auto local=std::make_unique<SqliteHistoryRepository>();
            bool ok=local->open(sqlitePath,&error,true);
            if(ok) {
                // 旧 JSON 只迁移，不删除；用户的既有数据和手工备份始终可恢复。
                state->legacyDirectory=legacyJsonDirectory;
                state->migrationFiles=QDir(legacyJsonDirectory).entryList({"*.json"},QDir::Files);
                state->localRepository=std::move(local);
                initializeLocalNext();
                return;
            }
            completeLocalInitialization(false,0,0,error);
        },Qt::QueuedConnection);
    }
}

MySqlHistoryWorker::~MySqlHistoryWorker()
{
    shutdown();
    // 正常窗口关闭先异步等待 stopped；这里只为提前销毁对象提供安全兜底。
    // 不 terminate 线程，避免在事务中强行中断；后台不使用阻塞式 GUI 回调。
    databaseThread.wait();
    reportPool.waitForDone();
}

void MySqlHistoryWorker::initializeLocalNext()
{
    if(isStopping())return;
    QString error;
    if(!state->summaryBackfillDone){
        const int count=state->localRepository->backfillSummaries(state->migrationCursor,8,&error);
        if(count<0){
            completeLocalInitialization(false,0,0,error);
            return;
        }
        state->summaryBackfillDone=count<8;
    } else if(state->migrationIndex<state->migrationFiles.size()) {
        // 每次仅迁移一个完整 JSON，保存/关闭任务可以在文件之间插入。
        BenchmarkSession session;
        const auto path=QDir(state->legacyDirectory).filePath(state->migrationFiles[state->migrationIndex++]);
        if(BenchmarkJsonLoader().loadSession(path,session)&&state->localRepository->save(session,&error))
            ++state->migrationImported;
        else ++state->migrationSkipped;
    } else {
        const int imported=state->migrationImported,skipped=state->migrationSkipped;
        completeLocalInitialization(true,imported,skipped,{});
        return;
    }
    QTimer::singleShot(0,context,[this]{initializeLocalNext();});
}

void MySqlHistoryWorker::completeLocalInitialization(bool ok,int imported,int skipped,const QString& error)
{
    // 初始化期间的查询保留最新一次；迁移完成后才查询，不能把尚未迁移误报为空库。
    previousMailbox.resume(context);browseMailbox.resume(context);
    configurationMailbox.resume(context);overviewMailbox.resume(context);
    QMetaObject::invokeMethod(this,[this,ok,imported,skipped,error]{
        initializingLocal=false;if(isStopping())return;
        localReady=ok;emit localStorageReady(ok,imported,skipped,error);
        if(pageCounter&&!pageActive)dispatchPage();
        if(reportCounter.load()&&!reportActive)dispatchReport();
        if(loadCounter&&!loadActive)dispatchLoad();
    },Qt::QueuedConnection);
}

quint64 MySqlHistoryWorker::connectDatabase(const MySqlConnectionSettings& settings, bool persist)
{
    if (isStopping()) return 0;
    const quint64 request = ++requestCounter;
    connectionMailbox.post(context, [this, settings, persist, request] {
        if(isStopping()||request!=requestCounter.load())return;
        Q_ASSERT(QThread::currentThread() == &databaseThread);
        QString error;
        // 先验证新连接，失败保留旧连接；不把 QSqlDatabase 从主线程搬过来。
        auto candidate = std::make_unique<MySqlHistoryRepository>(state->validation);
        bool success = candidate->open(settings, &error);
        if (success && persist) success = settings.saveProtected(&error);
        if (success) {
            ++state->syncGeneration; state->syncing = false;
            state->repository = std::move(candidate);
        }
        const bool retained = state->repository && state->repository->isOpen();
        QMetaObject::invokeMethod(this, [this, settings, request, success, retained, error] {
            if (request!=requestCounter || isStopping()) return;
            connected = retained;
            if (success) activeSettings = settings;
            emit connectionFinished(request,success,retained,error);
        }, Qt::QueuedConnection);
    });
    return request;
}

void MySqlHistoryWorker::save(const BenchmarkSession& session,const QVariantMap& context)
{
    if (isStopping()) return;
    if(acceptedSaves.fetch_add(1)>=16){
        --acceptedSaves;
        emit saveFinished(false,QStringLiteral("后台保存队列已满，请等待后重试；当前测试仍保留在内存中。"));
        return;
    }
    // 不可变共享快照只复制一次，避免事件排队时再次复制百万帧。
    const auto frozen=std::make_shared<const BenchmarkSession>(session);
    // 编码、排序校验与指纹在 CPU 线程准备；数据库线程只提交不可变记录。
    reportPool.start(QRunnable::create([this,frozen,context]{
        QByteArray payload,metadata;QString id,preparationError;
        try {
            BenchmarkSession verified;
            payload=BenchmarkJsonExporter().serialize(*frozen);
            if(BenchmarkHistoryStore::gameKey(frozen->gameName).isEmpty()||!frozen->testTime.isValid()
                ||frozen->frames.empty()||!BenchmarkJsonLoader().parse(payload,verified))preparationError="无效测试不能写入本地历史。";
            else {id=BenchmarkHistoryStore::fingerprint(*frozen);metadata=BenchmarkSummary::metadata(payload);}
        }catch(const std::exception&){preparationError="保存准备失败，当前测试仍保留在内存中。";}
        QMetaObject::invokeMethod(this->context, [this, frozen,payload=std::move(payload),metadata=std::move(metadata),id,preparationError,context] {
        const auto& session=*frozen;
        QString error=preparationError;
        const bool localOk=error.isEmpty()&&state->localRepository && state->localRepository->savePrepared(session,payload,id,metadata,&error,context);
        // 原记录或历史基准改变后，下次请求必须重新验证缓存。
        if (localOk) state->reportDirty = true;
        bool remoteOk=true;
        if(preparationError.isEmpty()&&state->repository) {
            QString remoteError;
            remoteOk=state->repository->save(session,&remoteError);
            if(!remoteOk) error+=(error.isEmpty()?QString():"\n")+remoteError;
        }
        // SQLite 是发布版的主存储；可选 MySQL 写入失败只作为同步警告，
        // 不能把已经安全落盘的本地测试判成“整体保存失败”。
        const bool ok=localOk;
        if(!localOk && error.isEmpty()) error="SQLite 历史保存失败。";
        --acceptedSaves;
        QMetaObject::invokeMethod(this, [this,ok,error] { emit saveFinished(ok,error); }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
    }));
}

void MySqlHistoryWorker::previous(const BenchmarkSession& current, quint64 revision)
{
    if (isStopping()) return;
    const auto generation=++previousCounter;
    // 比较检索只需游戏与时间，不在调用线程复制当前记录的全部帧。
    BenchmarkSession key;key.gameName=current.gameName;key.testTime=current.testTime;
    previousMailbox.post(context, [this,current=std::move(key),revision,generation] {
        if (isStopping() || generation!=previousCounter.load()) return;
        QStringList warnings;
        BenchmarkSessionList history;
        QHash<QString,int> seen;
        auto append=[&](BenchmarkSessionList source) {
            for(auto& s:source) { const auto id=BenchmarkHistoryStore::fingerprint(s);
                if(state->localRepository && state->localRepository->isTrashed(id)) continue;
                if(!seen.contains(id)){seen.insert(id,static_cast<int>(history.size()));history.push_back(std::move(s));}
                else if(benchmarkTrustRank(s)>benchmarkTrustRank(history[seen.value(id)]))
                    history[seen.value(id)]=std::move(s); }
        };
        if(state->localRepository) { QStringList localWarnings; append(state->localRepository->previous(current,&localWarnings)); warnings.append(localWarnings); }
        if(state->repository) { QStringList remoteWarnings; append(state->repository->previous(current,&remoteWarnings)); warnings.append(remoteWarnings); }
        std::sort(history.begin(),history.end(),[](const auto&a,const auto&b){return a.testTime==b.testTime
            ?BenchmarkHistoryStore::fingerprint(a)<BenchmarkHistoryStore::fingerprint(b):a.testTime>b.testTime;});
        QMetaObject::invokeMethod(this, [this,revision,generation,history=std::move(history),warnings] {
            if(!isStopping()&&generation==previousCounter.load())emit historyReady(revision,history,warnings);
        }, Qt::QueuedConnection);
    });
}

quint64 MySqlHistoryWorker::browse(const QString& directory)
{
    if (isStopping()) return 0;
    const auto request=++browseCounter;
    browseMailbox.post(context,[this,directory,request] {
        if (isStopping() || request!=browseCounter.load()) return;
        BenchmarkSessionList sessions;
        QStringList warnings;
        QHash<QString,int> seen;
        auto append=[&](BenchmarkSession s) {
            if (s.frames.empty() || BenchmarkHistoryStore::gameKey(s.gameName).isEmpty()) return;
            const auto id=BenchmarkHistoryStore::fingerprint(s);
            if(state->localRepository && state->localRepository->isTrashed(id)) return;
            if (!seen.contains(id)) { seen.insert(id,static_cast<int>(sessions.size())); sessions.push_back(std::move(s)); }
            else if(benchmarkTrustRank(s)>benchmarkTrustRank(sessions[seen.value(id)]))
                sessions[seen.value(id)]=std::move(s);
        };
        if(state->localRepository) {
            QStringList localWarnings;
            for(auto& s:state->localRepository->all(&localWarnings)) append(std::move(s));
            warnings.append(localWarnings);
        } else {
            // 没有配置 SQLite 的独立测试仍可使用旧目录；正式程序总会配置本地库。
            QDir dir(directory);
            for(const auto& file:dir.entryList({"*.json"},QDir::Files)) { BenchmarkSession s;
                if(BenchmarkJsonLoader().loadSession(dir.filePath(file),s))append(std::move(s));
                else warnings.append("跳过无效本地记录："+file); }
        }
        if (state->repository) {
            QStringList sqlWarnings;
            for (auto& s : state->repository->all(&sqlWarnings)) append(std::move(s));
            warnings.append(sqlWarnings);
        }
        // 固定时间和指纹排序，重复刷新时同一时间的记录不会随机跳动。
        std::sort(sessions.begin(),sessions.end(),[](const auto& a,const auto& b) {
            if (a.testTime!=b.testTime) return a.testTime>b.testTime;
            return BenchmarkHistoryStore::fingerprint(a)<BenchmarkHistoryStore::fingerprint(b);
        });
        QMetaObject::invokeMethod(this,[this,request,sessions=std::move(sessions),warnings] {
            if (!isStopping()&&request==browseCounter.load()) emit browseReady(request,sessions,warnings);
        },Qt::QueuedConnection);
    });
    return request;
}

quint64 MySqlHistoryWorker::browseTrash()
{
    if(isStopping()) return 0;
    const auto request=++browseCounter;
    browseMailbox.post(context,[this,request] {
        if(isStopping() || request!=browseCounter.load())return;
        QStringList warnings;
        auto sessions=state->localRepository ? state->localRepository->trash(&warnings) : BenchmarkSessionList{};
        QMetaObject::invokeMethod(this,[this,request,sessions,warnings] {
            if(!isStopping()&&request==browseCounter.load()) emit browseReady(request,sessions,warnings);
        },Qt::QueuedConnection);
    });
    return request;
}
void MySqlHistoryWorker::setTrashed(const QString& id,bool trashed)
{
    if(isStopping()) return;
    QMetaObject::invokeMethod(this->context,[this,id,trashed] {
        QString error;
        bool ok=state->localRepository && state->localRepository->setTrashed(id,trashed,&error);
        if (ok) state->reportDirty = true;
        if(!state->localRepository) error="本地历史库未就绪。";
        QMetaObject::invokeMethod(this,[this,ok,error] { if(!isStopping()) emit trashChanged(ok,error); },Qt::QueuedConnection);
    },Qt::QueuedConnection);
}

quint64 MySqlHistoryWorker::page(const BenchmarkHistoryQuery& query)
{
    if(isStopping())return 0;pendingPage=query;++pageCounter;
    if(!pageActive)dispatchPage();return pageCounter;
}
void MySqlHistoryWorker::dispatchPage()
{
    if(initializingLocal)return;
    pageActive=true;const auto request=pageCounter;const auto query=pendingPage;
    QMetaObject::invokeMethod(this->context,[this,request,query] {
        BenchmarkHistoryPage result;
        if(!isStopping()&&state->localRepository)result=state->localRepository->page(query);
        else result.warnings.append("本地历史库尚未就绪。");
        QMetaObject::invokeMethod(this,[this,request,result=std::move(result)] {
            pageActive=false;if(isStopping())return;
            if(request==pageCounter)emit pageReady(request,result);else dispatchPage();
        },Qt::QueuedConnection);
    },Qt::QueuedConnection);
}
quint64 MySqlHistoryWorker::loadRecord(const QString& id,bool requireEligible)
{
    if(isStopping())return 0;
    pendingLoadId=id;pendingLoadEligible=requireEligible;++loadCounter;
    if(!loadActive)dispatchLoad();return loadCounter;
}
void MySqlHistoryWorker::dispatchLoad()
{
    if(initializingLocal)return;
    loadActive=true;const auto request=loadCounter;const auto id=pendingLoadId;
    const bool eligible=pendingLoadEligible;
    QMetaObject::invokeMethod(this->context,[this,request,id,eligible]{
        QString error;
        auto payload=state->localRepository&&!isStopping()?state->localRepository->loadPayload(id,&error):QByteArray();
        if(payload.isEmpty()&&error.isEmpty())error="本地历史库尚未就绪。";
        reportPool.start(QRunnable::create([this,request,id,eligible,payload=std::move(payload),error]() mutable {
            auto session=std::make_shared<BenchmarkSession>();
            try {
                if(!isStopping()&&error.isEmpty()){
                    if(!BenchmarkJsonLoader().parse(payload,*session)||BenchmarkHistoryStore::fingerprint(*session)!=id)
                        error="完整记录校验失败，请刷新历史。";
                    else if(eligible&&!BenchmarkProtocol::evaluate(*session).candidate)
                        error="这条记录不符合当前提交规则。";
                }
            } catch(const std::exception&){error="记录加载失败，请重试。";}
            QMetaObject::invokeMethod(this,[this,request,session,error]{
                loadActive=false;
                if(isStopping()){
                    if(databaseFinished&&!reportActive){stoppedFlag=true;emit stopped();}return;
                }
                if(request==loadCounter)emit recordReady(request,*session,error);
                else dispatchLoad();
            },Qt::QueuedConnection);
        }));
    },Qt::QueuedConnection);
}
quint64 MySqlHistoryWorker::report(const QStringList& ids,double from,double to,std::shared_ptr<const BenchmarkSession> completed,const QVariantMap& context)
{
    if(isStopping())return 0;pendingReport={ids,from,to,std::move(completed),context};const auto request=++reportCounter;
    if(!reportActive)dispatchReport();return request;
}
void MySqlHistoryWorker::dispatchReport()
{
    if(initializingLocal)return;
    reportActive=true;const auto request=reportCounter.load();auto query=pendingReport;pendingReport.completed.reset();
    QMetaObject::invokeMethod(this->context,[this,request,query=std::move(query)] {
        QVariantMap values;QString error;QByteArray rawPayload;QString rawId;
        auto* local=state->localRepository.get();
        if(!isStopping()&&local) {
            if(query.ids.size()>1) {
                auto rows=local->byIds(query.ids,&error);QList<QByteArray> payloads;QVariantList attachments;
                std::sort(rows.begin(),rows.end(),[&](const auto& a,const auto& b){return query.ids.indexOf(a.id)<query.ids.indexOf(b.id);});
                if(query.ids.size()>20 || rows.size()!=query.ids.size())error="请选择2至20条存在的记录。";
                for(const auto& row:rows) {
                    if(!error.isEmpty())break;
                    if(BenchmarkHistoryStore::gameKey(row.session.gameName)!=BenchmarkHistoryStore::gameKey(rows.front().session.gameName)){error="不同游戏不能叠加曲线。";break;}
                    payloads.append(local->loadPayload(row.id,&error));attachments.append(local->runContext(row.id));
                }
                if(error.isEmpty()) {
                    const auto groupStats=local->groupStatistics(rows.front().session.gameName,attachments.first().toMap().value("group").toString());
                    reportPool.start(QRunnable::create([this,request,query,rows,payloads,attachments,groupStats]{
                        QVariantMap reportValues;QString reportError;std::vector<BenchmarkSession> sessions;
                        try {
                            for(int i=0;i<payloads.size();++i) {
                                BenchmarkSession session;
                                if(!BenchmarkJsonLoader().parse(payloads[i],session)||BenchmarkHistoryStore::fingerprint(session)!=rows[i].id){reportError="比较记录校验失败。";break;}
                                sessions.push_back(std::move(session));
                            }
                            if(reportError.isEmpty()) {
                                reportValues=BenchmarkOverlayReport::build(sessions,query.from,query.to);reportValues["id"]=rows.front().id;
                                auto records=reportValues.value("overlayRecords").toList();
                                for(int i=0;i<records.size();++i){auto row=records[i].toMap();row["id"]=rows[i].id;row["context"]=attachments[i];records[i]=row;}
                                reportValues["overlayRecords"]=records;reportValues["context"]=attachments.first();
                                auto primary=reportValues.value("primaryReport").toMap();primary["id"]=rows.front().id;primary["context"]=attachments.first();primary["groupStatistics"]=groupStats;reportValues["primaryReport"]=primary;
                            }
                        }catch(const std::exception&){reportError="比较计算失败，请减少记录后重试。";}
                        QMetaObject::invokeMethod(this,[this,request,reportValues,reportError]{
                            reportActive=false;
                            if(isStopping()){if(databaseFinished&&!loadActive){stoppedFlag=true;emit stopped();}return;}
                            if(request==reportCounter.load())emit reportReady(request,reportValues,reportError);else dispatchReport();
                        },Qt::QueuedConnection);
                    }));return;
                }
            }
            if(query.completed) {
                state->reportSession=query.completed;
                state->reportContext=BenchmarkRunContext::normalized(query.context);
                state->reportIds.clear();
                state->reportHistory=local->summaries(BenchmarkHistoryStore::gameKey(query.completed->gameName),query.completed->testTime.toMSecsSinceEpoch(),&error);
                state->reportDirty=false;
            } else if(!query.ids.isEmpty()) {
                // 每次打开都检查轻量摘要，其他窗口/进程删除记录也不能绕过缓存。
                const auto rows=local->byIds(query.ids,&error);
                if(error.isEmpty()&&rows.size()!=query.ids.size())error="选中的记录已删除或不存在，请刷新历史。";
                if(error.isEmpty())for(const auto& row:rows)if(BenchmarkHistoryStore::gameKey(row.session.gameName)!=BenchmarkHistoryStore::gameKey(rows.front().session.gameName))error="不同游戏不做比较。";
                if(error.isEmpty() && (query.ids!=state->reportIds || state->reportDirty || !state->reportSession)) {
                    rawId=rows.front().id;rawPayload=local->loadPayload(rawId,&error);
                    state->reportSession.reset();
                    state->reportIds=query.ids;
                    state->reportHistory=query.ids.size()>1?rows:local->summaries(BenchmarkHistoryStore::gameKey(rows.front().session.gameName),rows.front().session.testTime.toMSecsSinceEpoch(),&error);
                    state->reportDirty=false;
                }
                if(!error.isEmpty()) { state->reportSession.reset(); state->reportIds.clear(); }
            } else if(state->reportDirty && state->reportSession && state->reportIds.isEmpty()) {
                // 内存中的刚完成报告保留原始帧，仅刷新它的历史基准。
                state->reportHistory=local->summaries(BenchmarkHistoryStore::gameKey(state->reportSession->gameName),state->reportSession->testTime.toMSecsSinceEpoch(),&error);
                state->reportDirty=false;
            }
            const QString contextId=!rawId.isEmpty()?rawId:state->reportSession?BenchmarkHistoryStore::fingerprint(*state->reportSession):QString();
            if(!query.completed && !contextId.isEmpty())state->reportContext=local->runContext(contextId);
            const auto attachment=state->reportContext;
            QString contextGame=state->reportSession?state->reportSession->gameName:QString();
            if(contextGame.isEmpty() && !contextId.isEmpty()){const auto contextRows=local->byIds({contextId});if(!contextRows.empty())contextGame=contextRows.front().session.gameName;}
            const auto groupStats=local->groupStatistics(contextGame,attachment.value("group").toString());
            // 新请求到达后，尚未开始的昂贵排序不执行；已运行的结果也不会回写新页面。
            if(error.isEmpty()&&request==reportCounter.load()&&(state->reportSession||!rawPayload.isEmpty())) {
                // 数据库只交付不可变快照；排序/报告计算交给独立 CPU 线程。
                const auto session=state->reportSession;
                const auto history=state->reportHistory;
                reportPool.start(QRunnable::create([this,request,session,history,query,rawPayload=std::move(rawPayload),rawId,attachment,groupStats]{
                    QVariantMap reportValues;QString reportError;
                    try {
                        if(!isStopping()&&request==reportCounter.load()){
                            auto validated=session;
                            if(!rawPayload.isEmpty()){
                                BenchmarkSession loaded;
                                if(!BenchmarkJsonLoader().parse(rawPayload,loaded)||BenchmarkHistoryStore::fingerprint(loaded)!=rawId)
                                    reportError="完整记录校验失败，不能生成报告。";
                                else validated=std::make_shared<const BenchmarkSession>(std::move(loaded));
                            }
                            if(validated&&reportError.isEmpty()){
                                const auto comparison=BenchmarkSessionComparator::compareSummaries(*validated,history);
                                reportValues=BenchmarkReport::build(*validated,{},query.from,query.to,&comparison);
                                reportValues["id"]=BenchmarkHistoryStore::fingerprint(*validated);reportValues["context"]=attachment;reportValues["groupStatistics"]=groupStats;
                            }
                        }
                    } catch(const std::exception&) {reportError="报告计算失败，请减少比较范围后重试。";}
                    QMetaObject::invokeMethod(this,[this,request,reportValues=std::move(reportValues),reportError]{
                        reportActive=false;
                        if(isStopping()){
                            if(databaseFinished&&!loadActive){stoppedFlag=true;emit stopped();}
                            return;
                        }
                        if(request==reportCounter.load())emit reportReady(request,reportValues,reportError);
                        else dispatchReport();
                    },Qt::QueuedConnection);
                }));
                return;
            }
        } else error="本地历史库尚未就绪。";
        QMetaObject::invokeMethod(this,[this,request,values=std::move(values),error] {
            reportActive=false;if(isStopping()){
                if(databaseFinished&&!loadActive){stoppedFlag=true;emit stopped();}return;
            }
            if(request==reportCounter.load())emit reportReady(request,values,error);else dispatchReport();
        },Qt::QueuedConnection);
    },Qt::QueuedConnection);
}
void MySqlHistoryWorker::chooseLatest(const QString& process,const QString& game,quint64 revision)
{
    if(isStopping())return;
    const auto generation=++configurationCounter;
    configurationMailbox.post(context,[this,process,game,revision,generation] {
        if(isStopping()||generation!=configurationCounter.load())return;
        QString error;
        const auto previous=state->localRepository?state->localRepository->latest(BenchmarkHistoryStore::gameKey(game),&error):BenchmarkHistorySummary{};
        if(!state->localRepository)error="本地历史库尚未就绪。";
        QMetaObject::invokeMethod(this,[this,process,game,revision,generation,previous,error] {
            if(isStopping()||generation!=configurationCounter.load())return;
            if(!error.isEmpty())emit queryFailed(error);
            else emit configurationReady(revision,process,game,previous);
        },Qt::QueuedConnection);
    });
}
quint64 MySqlHistoryWorker::overview()
{
    if(isStopping())return 0;const auto request=++overviewCounter;
    overviewMailbox.post(context,[this,request] {
        if(isStopping()||request!=overviewCounter.load())return;
        BenchmarkSessionList sessions;int eligible=0,testCount=0,gameCount=0;
        QString error;
        if(state->localRepository)for(auto& row:state->localRepository->overview(testCount,gameCount,eligible,&error)) sessions.push_back(std::move(row.session));
        else error="本地历史库尚未就绪。";
        QMetaObject::invokeMethod(this,[this,request,sessions=std::move(sessions),eligible,testCount,gameCount,error] {
            if(isStopping()||request!=overviewCounter.load())return;
            if(!error.isEmpty())emit queryFailed(error);
            else emit overviewReady(request,sessions,eligible,testCount,gameCount);
        },Qt::QueuedConnection);
    });return request;
}
void MySqlHistoryWorker::synchronize(const QString& directory)
{
    if (isStopping()) return;
    QMetaObject::invokeMethod(this->context, [this,directory] {
        const auto generation = ++state->syncGeneration;
        state->directory = directory;
        state->files = QDir(directory).entryList({"*.json"},QDir::Files);
        state->processed = state->imported = state->skipped = 0;
        state->syncing = true;
        synchronizeNext(generation);
    }, Qt::QueuedConnection);
}

void MySqlHistoryWorker::synchronizeNext(quint64 generation)
{
    if (generation != state->syncGeneration || !state->syncing) return;
    if (isStopping() || state->processed == state->files.size()) {
        const int imported=state->imported, skipped=state->skipped;
        const bool cancelled=isStopping(); state->syncing=false;
        QMetaObject::invokeMethod(this, [this,imported,skipped,cancelled] {
            emit syncFinished(imported,skipped,cancelled);
        }, Qt::QueuedConnection);
        return;
    }
    // 同步只追加/幂等更新；旧 JSON 保留，SQLite 与已连接 MySQL 分别写入。
    BenchmarkSession s;
    QString error;
    const QString path=QDir(state->directory).filePath(state->files[state->processed]);
    bool ok=BenchmarkJsonLoader().loadSession(path,s);
    if(ok && state->localRepository) {
        ok=state->localRepository->save(s,&error);
        if(ok) state->reportDirty=true;
    }
    if(ok && state->repository) ok=state->repository->save(s,&error);
    if(ok)
        ++state->imported;
    else ++state->skipped;
    const int processed=++state->processed, total=state->files.size();
    QMetaObject::invokeMethod(this, [this,processed,total] { emit syncProgress(processed,total); }, Qt::QueuedConnection);
    QTimer::singleShot(0,context,[this,generation] { synchronizeNext(generation); });
}

void MySqlHistoryWorker::useLocalOnly()
{
    if (isStopping()) return;
    connected=false;
    ++requestCounter; // 离线选择后，迟到的连接结果不能把界面改回在线。
    QMetaObject::invokeMethod(this->context, [this] {
        ++state->syncGeneration; state->syncing=false;
        state->repository.reset();
    }, Qt::QueuedConnection);
}

void MySqlHistoryWorker::shutdown()
{
    if (stopping.exchange(true)) return;
    QMetaObject::invokeMethod(this->context, [this] {finishDatabaseShutdown();},Qt::QueuedConnection);
}

void MySqlHistoryWorker::finishDatabaseShutdown()
{
        // 已接受的保存可能还在 CPU 线程准备，先排空，不能让连接提前被销毁。
        if(acceptedSaves.load()>0){QTimer::singleShot(10,context,[this]{finishDatabaseShutdown();});return;}
        // 此任务排在已有 save 之后；只取消批量剩余项，不丢弃已接收的单次保存。
        if (state->syncing) {
            const int imported=state->imported, skipped=state->skipped;
            QMetaObject::invokeMethod(this,[this,imported,skipped] { emit syncFinished(imported,skipped,true); },Qt::QueuedConnection);
        }
        ++state->syncGeneration; state->syncing=false;
        state->repository.reset();
        state->localRepository.reset(); // 两种 SQL 连接都在所属后台线程释放。
        databaseThread.quit();
}

void MySqlHistoryWorker::annotate(const QString& id,const QString& group,const QString& notes)
{
    if(isStopping())return;
    QMetaObject::invokeMethod(this->context,[this,id,group,notes]{
        QString error;const bool ok=state->localRepository && state->localRepository->updateNotes(id,group,notes,&error);
        if(ok)state->reportDirty=true;
        QMetaObject::invokeMethod(this,[this,id,ok,error]{emit contextSaved(id,ok,error);},Qt::QueuedConnection);
    },Qt::QueuedConnection);
}
