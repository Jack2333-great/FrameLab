#include "PlayerExperience.h"
#include "../mainwindow.h"
#include "core/BenchmarkReport.h"
#include "core/BenchmarkOverlaySelection.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/MySqlHistoryWorker.h"
#include "overlay/GameWindowLocator.h"
#include "overlay/OverlayController.h"
#include "WindowIcon.h"
#include <QSettings>
#include <QFileDialog>
#include <QPainter>
#include <QPainterPath>
#include <QImage>
#include <memory>
#include <vector>

PlayerExperience::PlayerExperience(MainWindow* owner,QObject* parent):QObject(parent),controller(owner)
{
    // 高频进度通知与低频历史/报告分开，记录过程中不重建整张历史列表。
    connect(owner,&MainWindow::playerStateChanged,this,&PlayerExperience::workflowChanged);
    connect(owner,&MainWindow::playerResultChanged,this,[this] {
        overlayFlags.clear();referenceCatalog.clear();referenceBaseId.clear();
        beginReport({},0,0,std::make_shared<BenchmarkSession>(controller->playerResult()));refresh();
    });
    auto* worker=owner->playerHistory();
    connect(worker,&MySqlHistoryWorker::pageReady,this,[this](quint64 request,const BenchmarkHistoryPage& result) {
        if(request!=historyRequest) return;
        loadingHistory=false;totalRows=result.total;currentPage=result.page;historyRows.clear();groupNames=result.groups;
        for(const auto& row:result.rows){const auto& s=row.session;historyRows.append(QVariantMap{{"id",row.id},{"game",s.gameName},{"when",s.testTime.toLocalTime().toString("yyyy-MM-dd HH:mm:ss")},{"configuration",BenchmarkSummary::configuration(s)},{"fps",s.result.averageFps},{"context",result.contexts.value(row.id)}});}
        if(referenceBrowsing)for(const auto& value:historyRows)referenceCatalog.insert(value.toMap().value("id").toString(),value.toMap());
        emit changed();if(!result.warnings.isEmpty())emit message(result.warnings.join("\n"));
        if(openLatestPending){openLatestPending=false;if(!historyRows.isEmpty())showReport(historyRows.first().toMap().value("id").toString());}
    });
    connect(worker,&MySqlHistoryWorker::reportReady,this,[this](quint64 request,const QVariantMap& values,const QString& error) {
        if(request!=reportRequest)return;loadingReport=false;
        if(values.isEmpty() && !error.isEmpty()){overlayFlags=previousOverlayFlags;emit changed();emit message(error);return;}
        reportValues=values;
        if(!values.isEmpty() && !values.value("rangeActive").toBool())fullReportValues=values;
        const auto primary=primaryReport();pendingPrimaryId=primary.value("id").toString();
        if(referenceBaseId.isEmpty() && values.contains("primaryReport") && !overlayFlags.isEmpty())
            for(const auto& key:BenchmarkOverlaySelection::keys(primary))overlayFlags[key]=overlayFlags.value("fps");
        referenceBaseId=pendingPrimaryId;
        emit changed();if(!error.isEmpty())emit message(error);
    });
    connect(worker,&MySqlHistoryWorker::configurationReady,this,[this](quint64 revision,const QString& process,const QString& game,const BenchmarkHistorySummary& previous) {
        if(revision!=choiceRevision)return;choosing=false;
        controller->selectPlayerGame(process,game,previous.id.isEmpty()?nullptr:&previous.session);
        emit workflowChanged();if(startAfterChoice){startAfterChoice=false;controller->startPlayerTest();}
    });
    connect(worker,&MySqlHistoryWorker::trashChanged,this,[this](bool ok,const QString& error) {
        emit message(ok ? "已更新本地回收站；原始记录可以恢复。" : error);
        if(ok && !pendingRemovedPrimary.isEmpty()){pendingRemovedPrimary.clear();openHistory();}
        else {pendingRemovedPrimary.clear();refresh(showingTrash);}
    });
    connect(worker,&MySqlHistoryWorker::saveFinished,this,[this](bool ok,const QString&) {
        if(ok){refresh();if(reportIds.isEmpty() && !reportValues.isEmpty() && !loadingReport){const auto curve=reportValues.value("curve").toMap();zoom(curve.value("left").toDouble(),reportValues.value("selection").toMap().value("active").toBool()?curve.value("right").toDouble():0);}}
    });
    connect(worker,&MySqlHistoryWorker::contextSaved,this,[this](const QString& id,bool ok,const QString& error){
        if(id!=contextSaveId)return;savingContext=false;emit changed();emit contextUpdateFinished(ok);
        if(ok){refresh(showingTrash);if(reportValues.value("id")==id){const auto selection=reportValues.value("selection").toMap();zoom(selection.value("from").toDouble(),selection.value("to").toDouble());}}
        emit message(ok?"备注与分组已保存；原始成绩保持不变。":error);
    });
    refresh();
}
PlayerExperience::~PlayerExperience()
{
    // 扫描是有界只读任务；销毁时等待结束，避免回调访问已释放模型。
    if(scanThread) { scanThread->wait(); delete scanThread; }
}
QVariantMap PlayerExperience::primaryReport()const
{return reportValues.contains("primaryReport")?reportValues.value("primaryReport").toMap():reportValues;}
QString PlayerExperience::currentReportId()const
{return primaryReport().value("id",pendingPrimaryId).toString();}
QVariantList PlayerExperience::references()const
{
    QVariantList rows;for(const auto& id:BenchmarkOverlaySelection::references(overlayFlags))rows.append(referenceCatalog.value(id,QVariantMap{{"id",id}}));return rows;
}
bool PlayerExperience::anyOverlay()const
{return !BenchmarkOverlaySelection::references(overlayFlags).isEmpty();}
QVariantMap PlayerExperience::displayReport(const QVariantMap& raw)const
{return BenchmarkOverlaySelection::display(raw,overlayFlags);}
QStringList PlayerExperience::curveReferences(const QString& key)const
{return overlayFlags.value(key).toStringList();}
bool PlayerExperience::reportFullyOverlaid(const QString& id)const
{
    const auto keys=BenchmarkOverlaySelection::keys(primaryReport());
    for(const auto& key:keys)if(!curveReferences(key).contains(id))return false;
    return !keys.isEmpty();
}
QVariantMap PlayerExperience::report()const{return displayReport(reportValues);}
void PlayerExperience::enterHistory()
{if(reportValues.isEmpty() && !loadingReport && !openLatestPending)openHistory();}
void PlayerExperience::openHistory(const QString& game)
{
    reportRequest=0;loadingReport=false;
    openLatestPending=true;overlayFlags.clear();referenceCatalog.clear();referenceBaseId.clear();pendingPrimaryId.clear();reportIds.clear();reportValues.clear();fullReportValues.clear();
    showingTrash=false;filter(game,QString());emit reportRequested();
}
void PlayerExperience::browseReports()
{showingTrash=false;filter(QString(),QString());}
void PlayerExperience::browseReferences()
{
    if(currentReportId().isEmpty())return;
    referenceBrowsing=true;showingTrash=false;currentPage=0;gameFilter.clear();configFilter.clear();groupFilter.clear();daysFilter=0;requestPage();
}
void PlayerExperience::setReferenceChecked(const QString& id,bool checked)
{
    if(loadingReport || id==currentReportId() || (checked && !referenceCatalog.contains(id)))return;
    auto next=overlayFlags;
    for(const auto& key:BenchmarkOverlaySelection::keys(primaryReport())) {
        auto ids=next.value(key).toStringList();ids.removeAll(id);if(checked)ids.append(id);next[key]=ids;
    }
    applyOverlayChoices(next);
}
bool PlayerExperience::setCurveReferences(const QString& key,const QStringList& ids)
{
    if(loadingReport || !BenchmarkOverlaySelection::keys(primaryReport()).contains(key))return false;
    QStringList unique;
    for(const auto& id:ids) {
        if(id==currentReportId() || !referenceCatalog.contains(id))return false;
        if(!unique.contains(id))unique.append(id);
    }
    auto next=overlayFlags;next[key]=unique;return applyOverlayChoices(next);
}
bool PlayerExperience::applyOverlayChoices(const QVariantMap& next)
{
    if(loadingReport)return false;
    if(BenchmarkOverlaySelection::references(next).size()>19){emit message("同时最多叠加19份参考报告，请先取消部分选择。");return false;}
    previousOverlayFlags=overlayFlags;overlayFlags=next;requestComparison();return true;
}
void PlayerExperience::requestComparison()
{
    if(loadingReport || currentReportId().isEmpty())return;
    const auto active=BenchmarkOverlaySelection::references(overlayFlags);
    if(active.isEmpty()){reportIds={currentReportId()};emit changed();return;}
    QStringList ids{currentReportId()};ids.append(active);
    QStringList cached;for(const auto& row:reportValues.value("overlayRecords").toList())cached.append(row.toMap().value("id").toString());
    if(cached==ids){reportIds=ids;emit changed();return;}
    const auto selection=primaryReport().value("selection").toMap();reportIds=ids;loadingReport=true;
    reportRequest=controller->playerHistory()->report(ids,selection.value("from").toDouble(),selection.value("to").toDouble());emit changed();
}
QString PlayerExperience::state() const { return controller->playerState(); }
QString PlayerExperience::target() const { return controller->playerTarget(); }
bool PlayerExperience::busy() const { return choosing || controller->playerBusy(); }
void PlayerExperience::start() { if(choosing){startAfterChoice=true;return;}controller->startPlayerTest(); }
void PlayerExperience::stop() { startAfterChoice=false;controller->stopPlayerTest(); }
void PlayerExperience::scan()
{
    if(scanThread) return;
    struct Found { GameWindowInfo window; QImage icon; };
    auto found=std::make_shared<QVector<Found>>();
    scanThread=QThread::create([found] {
        auto windows=GameWindowLocator().visibleWindows();
        // 单次最多 80 项，图标探测有超时；不在 GUI 线程等待其它程序响应。
        for(const auto& w:windows) {
            if(found->size()>=80) break;
            found->append({w,FrameLab::windowIcon(w.nativeHandle,w.processId)});
        }
    });
    connect(scanThread,&QThread::finished,this,[this,found] {
        windowRows.clear();
        for(const auto& row:*found) windowRows.append(QVariantMap{{"process",row.window.processName},{"title",row.window.title},{"icon",FrameLab::windowIconUrl(row.icon)}});
        auto* done=scanThread; scanThread=nullptr; done->deleteLater(); emit changed();
    });
    scanThread->start(); emit changed();
}
void PlayerExperience::choose(const QString& process,const QString& game)
{
    if(game.trimmed().isEmpty()) { emit message("请确认游戏名称，不会把普通窗口自动当作游戏。"); return; }
    if(controller->playerBusy()){emit message("测试期间不能更换目标游戏。");return;}
    choosing=true;startAfterChoice=false;controller->selectPlayerGame(process,game,nullptr);
    controller->playerHistory()->chooseLatest(process,game,++choiceRevision);emit workflowChanged();
    QSettings().setValue("player/lastConfirmedGame",game.trimmed());
    emit changed();
}
void PlayerExperience::refresh(bool trash)
{
    if(showingTrash!=trash)currentPage=0;
    showingTrash=trash;
    requestPage();
}
void PlayerExperience::filter(const QString& game,const QString& configuration,int days,const QString& group)
{ referenceBrowsing=false;gameFilter=game.trimmed(); configFilter=configuration.trimmed();groupFilter=group; daysFilter=qMax(0,days); currentPage=0; requestPage(); }
void PlayerExperience::turnPage(int page)
{ currentPage=qBound(0,page,qMax(0,(totalRows-1)/20));requestPage(); }
void PlayerExperience::requestPage()
{
    loadingHistory=true;historyRows.clear();
    BenchmarkHistoryQuery query;query.game=gameFilter;query.configuration=configFilter;query.page=currentPage;query.trash=showingTrash;query.group=groupFilter;
    if(referenceBrowsing){query.exactGameKey=BenchmarkHistoryStore::gameKey(primaryReport().value("game").toString());query.game.clear();query.configuration.clear();query.group.clear();query.trash=false;}
    if(daysFilter)query.sinceMs=QDateTime::currentDateTime().addDays(-daysFilter).toMSecsSinceEpoch();
    historyRequest=controller->playerHistory()->page(query);emit changed();
}
void PlayerExperience::showReport(const QString& id)
{
    overlayFlags.clear();referenceCatalog.clear();referenceBaseId.clear();pendingPrimaryId=id;
    beginReport({id});
}
void PlayerExperience::showCurrentReport()
{
    // 摘要始终对应本次完成的冻结快照，不复用用户刚浏览过的其他历史报告。
    if(controller->playerBusy() || !controller->playerHasResult()) return;
    overlayFlags.clear();referenceCatalog.clear();referenceBaseId.clear();
    beginReport({},0,0,std::make_shared<BenchmarkSession>(controller->playerResult()));
}
void PlayerExperience::zoom(double from,double to)
{
    if(!std::isfinite(from)||!std::isfinite(to)||from<0||to<0) return;
    if(!anyOverlay() && !currentReportId().isEmpty())reportIds={currentReportId()};
    loadingReport=true;reportRequest=controller->playerHistory()->report(reportIds,from,to);emit changed();
}
void PlayerExperience::selectRange(double from,double to)
{
    const auto shown=report();const double limit=shown.value("overlayDuration",shown.value("duration")).toDouble();
    if(loadingReport || reportValues.isEmpty() || !std::isfinite(from) || !std::isfinite(to) || from<0 || to<=from
        || from>=limit) {emit message("请选择完整记录范围内有效的起止时间。");return;}
    zoom(from,qMin(to,limit));
}
void PlayerExperience::exportSelectionImage(bool showDisplayedFps)
{
    if(loadingReport || !reportValues.value("selection").toMap().value("active").toBool())return;
    const auto path=QFileDialog::getSaveFileName(nullptr,"保存区间分析图片",QString(),"PNG (*.png)");
    if(!path.isEmpty())emit message(saveReportImage(path,true,showDisplayedFps)?"已保存区间图片；完整记录不变。":"区间图片保存失败。");
}
void PlayerExperience::compare(const QStringList& ids)
{
    if(ids.size()<2||ids.size()>20){emit message("请选择2至20次同游戏测试叠加。");return;}
    pendingPrimaryId=ids.first();referenceCatalog.clear();overlayFlags.clear();
    for(int i=1;i<ids.size();++i)referenceCatalog.insert(ids[i],QVariantMap{{"id",ids[i]}});
    // 兼容内部直接比较入口；所有具体传感器的名单在报告返回时补齐。
    overlayFlags["fps"]=ids.mid(1);referenceBaseId.clear();
    beginReport(ids);
}
void PlayerExperience::beginReport(const QStringList& ids,double from,double to,std::shared_ptr<const BenchmarkSession> completed)
{
    reportIds=ids;reportValues.clear();fullReportValues.clear();loadingReport=true;
    reportRequest=controller->playerHistory()->report(ids,from,to,std::move(completed),ids.isEmpty()?controller->playerResultContext():QVariantMap{});emit changed();emit reportRequested();
}
void PlayerExperience::remove(const QString& id) { if(id==currentReportId())pendingRemovedPrimary=id;controller->playerHistory()->setTrashed(id,true); }
void PlayerExperience::restore(const QString& id) { controller->playerHistory()->setTrashed(id,false); }
void PlayerExperience::preset(int index)
{
    if(auto* overlay=controller->findChild<OverlayController*>()) overlay->applyPreset(index);
}
void PlayerExperience::exportImage(bool showDisplayedFps)
{
    if(fullReportValues.isEmpty()||loadingReport) return;
    const auto path=QFileDialog::getSaveFileName(nullptr,"保存报告图片",QString(),"PNG (*.png)");
    if(path.isEmpty()) return;
    emit message(saveReportImage(path,false,showDisplayedFps) ? "已保存分享图片。" : "图片保存失败。");
}
bool PlayerExperience::saveReportImage(const QString& path,bool selection,bool showDisplayedFps) const
{
    if(fullReportValues.isEmpty() || path.isEmpty()||loadingReport)return false;
    // 独立绘制可分享摘要，不截取正在拉伸的窗口，不包含用户名/序列号/路径。
    const auto values=displayReport(selection?reportValues:fullReportValues);
    const auto selected=values.value("selection").toMap();
    if(selection && (!selected.value("active").toBool() || !selected.value("available").toBool()))return false;
    const auto metrics=selection?selected:values;
    const auto settings=values.value("savedGameSettings").toList();
    const bool detailed=values.value("detailedConfiguration").toBool();
    const int settingsHeight=detailed?80+((settings.size()+1)/2)*70:0;
    const auto environment=values.value("environmentSnapshot").toList();
    const int environmentHeight=environment.isEmpty()?0:80+((environment.size()+1)/2)*70;
    const auto selectedHardware=selection?selected.value("hardware").toList():QVariantList{};
    const int hardwareHeight=selectedHardware.isEmpty()?0:80+selectedHardware.size()*64;
    const auto overlays=values.value("overlays").toList();
    auto overlayRecords=values.value("overlayRecords").toList();
    overlayRecords.erase(std::remove_if(overlayRecords.begin(),overlayRecords.end(),[&](const QVariant& record) {
        const auto label=record.toMap().value("label");
        return std::none_of(overlays.cbegin(),overlays.cend(),[&](const QVariant& line){return line.toMap().value("label")==label;});
    }),overlayRecords.end());
    const int overlayHeight=overlayRecords.isEmpty()?0:60+overlayRecords.size()*64;
    QImage image(1440,900+settingsHeight+environmentHeight+hardwareHeight+overlayHeight,QImage::Format_ARGB32_Premultiplied); image.fill(QColor("#f8f6fc"));
    QPainter p(&image); p.setRenderHint(QPainter::Antialiasing); p.setPen(QColor("#3d275c"));
    QFont font("Microsoft YaHei UI"); font.setPixelSize(36); font.setBold(true); p.setFont(font);
    p.drawText(60,80,p.fontMetrics().elidedText("FRAME LAB · "+(selection?QString("区间分析 · "):QString())+values.value("game").toString(),Qt::ElideRight,1320));
    font.setPixelSize(22); font.setBold(false); p.setFont(font);
    p.drawText(60,125,selection?QString("选区 %1—%2 秒 · %3 帧 · 完整原始记录保留").arg(selected.value("from").toDouble(),0,'f',3).arg(selected.value("to").toDouble(),0,'f',3).arg(selected.value("frames").toInt()):values.value("configuration").toString());
    const auto displayed=showDisplayedFps ? values.value("displayedCurve").toMap() : QVariantMap{};
    const auto displayedStats=displayed.value("statistics").toMap();
    const auto fpsStatisticsText=[](const QVariantMap& stats) {
        if(!stats.value("available").toBool())return QStringLiteral("无有效采样");
        return QStringLiteral("最高 %1 / 最低 %2 / 平均 %3 FPS")
            .arg(stats.value("maximum").toDouble(),0,'f',2)
            .arg(stats.value("minimum").toDouble(),0,'f',2)
            .arg(stats.value("average").toDouble(),0,'f',2);
    };
    QString frameSummary=QString("平均原始 %1 FPS    1% Low %2 FPS    P99 %3 ms")
        .arg(metrics.value("fps").toDouble(),0,'f',2)
        .arg(metrics.value("low").toDouble(),0,'f',2).arg(metrics.value("p99").toDouble(),0,'f',2);
    const auto latency=values.value("latencyCurve").toMap().value("statistics").toMap();
    if(latency.value("available").toBool())
        frameSummary+=QString("    平均%1 %2 ms").arg(values.value("latencyLabel").toString())
            .arg(latency.value("average").toDouble(),0,'f',2);
    p.drawText(60,175,frameSummary);
    if(showDisplayedFps) {
        p.setPen(QColor("#087d89"));
        p.drawText(60,205,QStringLiteral("显示 FPS · ")+fpsStatisticsText(displayedStats));
    }
    const auto curve=values.value("curve").toMap(); const auto points=curve.value("points").toList();
    const auto displayedOverlays=showDisplayedFps ? values.value("displayedOverlays").toList() : QVariantList{};
    const double left=curve.value("left").toDouble(),right=curve.value("right").toDouble();
    double upper=std::max({1.0,curve.value("upper").toDouble(),displayed.value("upper").toDouble()});
    for(const auto& entry:displayedOverlays)upper=std::max(upper,entry.toMap().value("curve").toMap().value("upper").toDouble());
    auto drawCurve=[&](const QVariantList& samples,const QColor& color) {
        QPainterPath line;bool first=true;
        for(const auto& v:samples){const auto point=v.toMap();if(point.value("y").isNull()){first=true;continue;}
            QPointF at(180+1200*(point.value("x").toDouble()-left)/qMax(.001,right-left),550-300*point.value("y").toDouble()/upper);
            if(first){line.moveTo(at);first=false;}else line.lineTo(at);}
        p.setPen(QPen(color,1.2));p.drawPath(line);
    };
    const QColor originalInk("#865aca"), displayedInk("#087d89");
    if(overlays.isEmpty())drawCurve(points,originalInk);
    else for(const auto& v:overlays){const auto line=v.toMap();drawCurve(line.value("curve").toMap().value("points").toList(),QColor(line.value("color").toString()));}
    if(displayedOverlays.isEmpty())drawCurve(displayed.value("points").toList(),displayedInk);
    else for(const auto& v:displayedOverlays){const auto line=v.toMap();drawCurve(line.value("curve").toMap().value("points").toList(),QColor(line.value("color").toString()));}
    struct Reference { QString label; QColor color; double y; int phase; };
    std::vector<Reference> references;
    const bool hasDisplayedStats=displayedStats.value("available").toBool();
    const auto addReferences=[&](const QVariantMap& stats,const QString& prefix,const QStringList& colors) {
        if(!stats.value("available").toBool())return;
        const QStringList keys={"maximum","minimum","average"},names={"最高","最低","平均"};
        for(int i=0;i<keys.size();++i) {
            const double value=stats.value(keys[i]).toDouble();
            references.push_back({prefix+names[i]+" "+QString::number(value,'f',1),QColor(colors[i]),
                550-300*value/upper,int(references.size())});
        }
    };
    addReferences(curve.value("statistics").toMap(),hasDisplayedStats?QStringLiteral("原始"):QString(),{"#a34120","#245d96","#26744b"});
    addReferences(displayedStats,QStringLiteral("显示"),{"#963052","#83601a","#4c5390"});
    std::stable_sort(references.begin(),references.end(),[](const Reference& a,const Reference& b){return a.y<b.y;});
    double labelY=228;
    for(size_t i=0;i<references.size();++i) {
        const auto& reference=references[i];
        labelY=qBound(labelY+22,reference.y,550-22*double(references.size()-i-1));
        QPen referencePen(reference.color,1,Qt::CustomDashLine);
        referencePen.setDashPattern({3,15});referencePen.setDashOffset(reference.phase*3);
        p.setPen(referencePen);p.drawLine(QPointF(180,reference.y),QPointF(1380,reference.y));
        p.drawText(QRectF(28,labelY-20,142,24),Qt::AlignRight,reference.label);
    }
    p.setPen(QColor("#6b587e"));
    p.drawText(60,225,QStringLiteral("帧率（FPS）"));
    if(overlays.isEmpty()) {
        p.setPen(originalInk);p.drawText(220,225,QStringLiteral("原始 FPS"));
        if(hasDisplayedStats) {
            p.setPen(displayedInk);p.drawText(350,225,QStringLiteral("显示 FPS"));
        }
    }
    p.setPen(QColor("#6b587e"));
    p.drawText(1220,585,QStringLiteral("时间（秒）"));
    const auto diagnostics=values.value("diagnostics").toMap();const auto alerts=diagnostics.value("alerts").toList();
    font.setPixelSize(20);p.setFont(font);
    p.drawText(60,625,selection?QString("区间 %1 秒 · 完整帧累计 %2 秒 · 0.1% Low %3 FPS").arg(selected.value("windowDuration").toDouble(),0,'f',3).arg(selected.value("frameDuration").toDouble(),0,'f',3).arg(selected.value("zeroLow").toDouble(),0,'f',2):"性能检查 · "+diagnostics.value("summary").toString());
    // 分享图保留两项优先提示；完整依据及建议在软件报告中查看。
    font.setPixelSize(17);p.setFont(font);
    for(int i=0;!selection && i<std::min(2,int(alerts.size()));++i) {
        const auto alert=alerts[i].toMap();p.setPen(QColor(alert.value("level")=="warning"?"#a44961":"#806095"));
        const QString text=alert.value("title").toString()+" · "+alert.value("evidence").toString();
        p.drawText(60,665+i*32,p.fontMetrics().elidedText(text,Qt::ElideRight,1320));
    }
    p.setPen(QColor("#9786a7"));font.setPixelSize(16);p.setFont(font);
    if(selection)p.drawText(QRect(60,665,1320,90),Qt::TextWordWrap,selected.value("notice").toString()+"\n"+selected.value("clockNote").toString());
    else p.drawText(60,740,QString("参考提醒，不作为损坏或热降频判定；完整 %1 项观察及建议请查看软件报告。").arg(alerts.size()));
    p.drawText(60,790,values.value("measurement").toString());
    p.drawText(QRect(60,820,1320,70),Qt::TextWordWrap,values.value("notice").toString());
    if(detailed) {
        font.setPixelSize(23);font.setBold(true);p.setFont(font);p.setPen(QColor("#59426f"));
        p.drawText(60,940,"测试时保存的游戏画面设置");
        for(int i=0;i<settings.size();++i) {
            const auto row=settings[i].toMap();const int x=60+(i%2)*680,y=980+(i/2)*70;
            font.setBold(false);font.setPixelSize(17);p.setFont(font);p.setPen(QColor("#705b82"));
            p.drawText(QRect(x,y,640,28),Qt::TextSingleLine,p.fontMetrics().elidedText(row.value("label").toString(),Qt::ElideRight,640));
            font.setPixelSize(21);p.setFont(font);p.setPen(QColor("#59426f"));
            p.drawText(QRect(x,y+28,640,32),Qt::TextSingleLine,p.fontMetrics().elidedText(row.value("value").toString(),Qt::ElideRight,640));
        }
    }
    if(!environment.isEmpty()) {
        const int start=900+settingsHeight;
        font.setPixelSize(23);font.setBold(true);p.setFont(font);p.setPen(QColor("#59426f"));p.drawText(60,start+40,"测试开始时的环境快照");
        for(int i=0;i<environment.size();++i) {
            const auto row=environment[i].toMap();const int x=60+(i%2)*680,y=start+80+(i/2)*70;
            font.setBold(false);font.setPixelSize(17);p.setFont(font);p.setPen(QColor("#705b82"));
            p.drawText(QRect(x,y,640,28),Qt::TextSingleLine,p.fontMetrics().elidedText(row.value("label").toString(),Qt::ElideRight,640));
            font.setPixelSize(20);p.setFont(font);p.setPen(QColor("#59426f"));
            p.drawText(QRect(x,y+28,640,32),Qt::TextSingleLine,p.fontMetrics().elidedText(row.value("value").toString(),Qt::ElideRight,640));
        }
    }
    if(!selectedHardware.isEmpty()) {
        const int start=900+settingsHeight+environmentHeight;
        font.setPixelSize(23);font.setBold(true);p.setFont(font);p.drawText(60,start+40,"区间硬件 · 有效样本均值与范围");
        font.setBold(false);font.setPixelSize(19);p.setFont(font);
        for(int i=0;i<selectedHardware.size();++i) {
            const auto row=selectedHardware[i].toMap();QString text=row.value("device").toString()+" · "+row.value("label").toString()+"：";
            text+=row.value("available").toBool()?QString("平均 %1 / 最低 %2 / 最高 %3 %4 · %5 样本").arg(row.value("mean").toDouble(),0,'f',1).arg(row.value("minimum").toDouble(),0,'f',1).arg(row.value("maximum").toDouble(),0,'f',1).arg(row.value("unit").toString()).arg(row.value("count").toInt()):QString("未采集到有效样本");
            p.drawText(QRect(60,start+70+i*64,1320,60),Qt::TextWordWrap,text);
        }
    }
    if(!overlayRecords.isEmpty()) {
        const int start=900+settingsHeight+environmentHeight+hardwareHeight;
        font.setPixelSize(23);font.setBold(true);p.setFont(font);p.setPen(QColor("#59426f"));p.drawText(60,start+35,"曲线叠加 · 以各次录制起点对齐");
        font.setPixelSize(19);font.setBold(false);p.setFont(font);
        auto drawSeriesLabel=[&](const QVariantList& series,const QVariant& label,int x,int y,const QString& text) {
            const auto match=std::find_if(series.cbegin(),series.cend(),[&](const QVariant& line){return line.toMap().value("label")==label;});
            if(match==series.cend())return;
            p.setPen(QColor(match->toMap().value("color").toString()));p.drawText(x,y,text);
        };
        for(int i=0;i<overlayRecords.size();++i){const auto row=overlayRecords[i].toMap();const int y=start+75+i*64;
            p.setPen(QColor("#59426f"));
            p.drawText(60,y,row.value("label").toString());
            p.drawText(60,y+25,QStringLiteral("原始 FPS · ")+fpsStatisticsText(row.value("originalStatistics").toMap()));
            if(showDisplayedFps)p.drawText(700,y+25,QStringLiteral("显示 FPS · ")+fpsStatisticsText(row.value("displayedStatistics").toMap()));
            drawSeriesLabel(overlays,row.value("label"),1050,y,QStringLiteral("原始 FPS"));
            drawSeriesLabel(displayedOverlays,row.value("label"),1220,y,QStringLiteral("显示 FPS"));
        }
    }
    p.end();
    return image.save(path,"PNG");
}

void PlayerExperience::setDraftGroup(const QString& value){if(busy())return;runGroup=value.left(80);controller->setPlayerDraft(runGroup,runNotes);emit contextChanged();}
void PlayerExperience::setDraftNotes(const QString& value){if(busy())return;runNotes=value.left(4000);controller->setPlayerDraft(runGroup,runNotes);emit contextChanged();}
void PlayerExperience::saveContext(const QString& group,const QString& notes)
{
    if(loadingReport||savingContext||reportValues.isEmpty())return;
    contextSaveId=reportValues.value("id").toString();if(contextSaveId.isEmpty())return;
    savingContext=true;emit changed();controller->playerHistory()->annotate(contextSaveId,group,notes);
}
