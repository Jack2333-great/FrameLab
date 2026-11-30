#pragma once
#include "ui/PlayerExperience.h"
#include "ui/AppSettings.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/BenchmarkRunContext.h"
#include <QKeyEvent>
#include <QMouseEvent>
#include <QJSValue>
#include <QSet>
#include <algorithm>

// 使用真实Quick页面与隔离SQLite记录；固定帧仅验收分析/界面，不冒充实测游戏性能。
static int analysisWorkflowIntegrationProbe(QuickWorkspaceWindow& workspace,const QString& captures)
{
    int failures=0;auto check=[&](bool ok,const char* text){std::cout<<(ok?"PASS ":"FAIL ")<<text<<std::endl;failures+=!ok;};
    auto wait=[&](const std::function<bool()>& ready,int timeout=8000){QElapsedTimer t;t.start();while(!ready()&&t.elapsed()<timeout){QApplication::processEvents();QThread::msleep(10);}return ready();};
    auto jsVariant=[](QVariant value){return value.metaType()==QMetaType::fromType<QJSValue>()?value.value<QJSValue>().toVariant():value;};
    auto settle=[](int ms){QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();};
    std::function<QQuickItem*(QQuickItem*,const QString&)> visual=[&](QQuickItem* parent,const QString& name)->QQuickItem* {
        if(parent->objectName()==name && parent->window()==&workspace && parent->width()>0 && parent->isVisible())return parent;
        for(auto* child:parent->childItems())if(auto* found=visual(child,name))return found;return nullptr;
    };
    auto find=[&](const QString& name){return visual(workspace.contentItem(),name);};
    auto polish=[&]{workspace.raise();workspace.requestActivate();settle(250);workspace.grabWindow();settle(100);};
    auto reveal=[&](const QString& name)->QQuickItem* {
        int tab=-1;
        if(name.startsWith("hardwareTrend") || name.startsWith("hardwareCurveSelector_") || (name.startsWith("quickToggleOverlay_") || name.startsWith("quickClearOverlay_")) && !name.endsWith("_fps"))tab=1;
        else if(name.startsWith("quickReportMetric") || name=="quickChooseReportMetrics")tab=2;
        else if(name=="quickReportGroup" || name=="quickReportNotes" || name=="quickSaveRunContext")tab=3;
        else if(name=="quickTestEventTimeline" || name=="quickEventList")tab=4;
        else if(name=="quickReportSelectablePlot" || name.startsWith("quickRange") || name=="quickCancelRange" || name=="quickToggleOverlay_fps" || name=="quickClearOverlay_fps" || name=="quickShowDisplayedFps")tab=0;
        if(tab>=0)if(auto* button=find("quickReportTab_"+QString::number(tab)))QMetaObject::invokeMethod(button,"clicked");
        polish();auto* item=find(name);if(!item)return nullptr;
        for(auto* parent=item->parentItem();parent;parent=parent->parentItem())if(parent->inherits("QQuickFlickable")) {
            const double maximum=qMax(0.0,parent->property("contentHeight").toDouble()-parent->height());
            parent->setProperty("contentY",qBound(0.0,item->mapToItem(parent,QPointF()).y()+parent->property("contentY").toDouble()-40,maximum));break;
        }
        settle(200);return item;
    };
    auto click=[&](const QString& name){auto* item=reveal(name);if(!item)return false;
        if(!item->isEnabled())return false;
        const bool invoked=QMetaObject::invokeMethod(item,"clicked");settle(100);return invoked;
    };
    QDir().mkpath(captures);auto* owner=workspace.businessController();auto* settings=workspace.preferences();auto* history=owner->playerHistory();
    auto* experience=qobject_cast<PlayerExperience*>(workspace.rootObject()->property("playerExperience").value<QObject*>());
    check(experience && wait([&]{return history->isLocalReady();}),"isolated UI history is ready");if(!experience)return 1;
    workspace.navigate(5);
    check(find("quickChooseReferenceReports")&&find("quickChooseReferenceReports")->property("text")==QStringLiteral("对比"),"top-right comparison action uses the requested concise label");
    check(wait([&]{return !experience->historyLoading()&&!experience->reportLoading();})&&experience->currentReportId().isEmpty()&&!find("quickChooseReferenceReports")->isEnabled(),"empty history has no fabricated report or active overlay action");
    polish();check(workspace.grabWindow().save(QDir(captures).filePath("history-empty.png")),"empty history state screenshot saved");
    workspace.navigate(4);polish();check(click("quickRecordingShortcut")&&settings->recordingBinding(),"clicking recording shortcut enters real key capture mode");
    auto key=[&](int code,Qt::KeyboardModifiers modifiers){QKeyEvent event(QEvent::KeyPress,code,modifiers);QCoreApplication::sendEvent(&workspace,&event);};
    key(Qt::Key_F12,Qt::ControlModifier);check(!settings->shortcutDraftValid()&&settings->shortcutDraftStatus().contains("保留"),"actual key capture reports debugger/system reserved conflict");
    key(Qt::Key_F10,Qt::ControlModifier|Qt::ShiftModifier);check(!settings->shortcutDraftValid()&&settings->shortcutDraftStatus().contains("悬浮"),"actual key capture reports conflict with the app overlay key");
    key(Qt::Key_F8,Qt::ControlModifier|Qt::AltModifier|Qt::ShiftModifier);
    check(settings->shortcutDraftValid()&&settings->shortcutDraft()=="Ctrl+Alt+Shift+F8","typed combination is normalized and checked before confirmation");
    check(workspace.grabWindow().save(QDir(captures).filePath("shortcut-binding.png")),"binding feedback screenshot saved");
    check(click("quickApplyRecordingBinding")&&!settings->recordingBinding()&&settings->recordingShortcut()=="Ctrl+Alt+Shift+F8","confirm binds the captured combination through the real settings UI");
    click("quickRecordingShortcut");key(Qt::Key_F6,Qt::ControlModifier|Qt::AltModifier);click("quickCancelRecordingBinding");
    check(!settings->recordingBinding()&&settings->recordingShortcut()=="Ctrl+Alt+Shift+F8","canceling key capture preserves the existing binding");
    settings->setRecordingSounds(false);settings->setDarkMode(false);
    int saved=0;bool savedOk=true;const auto connection=QObject::connect(history,&MySqlHistoryWorker::saveFinished,&workspace,[&](bool ok,const QString& error){++saved;savedOk&=ok;if(!ok)std::cout<<"SAVE_ERROR "<<error.toStdString()<<std::endl;});
    QStringList ids;QVariantList events={QVariantMap{{"seconds",0.0},{"frameSeconds",0.0},{"kind","record_start"},{"label","开始录制"}},QVariantMap{{"seconds",2.0},{"frameSeconds",1.8},{"kind","focus_lost"},{"label","切出游戏"}},QVariantMap{{"seconds",3.0},{"frameSeconds",2.7},{"kind","power_battery"},{"label","电池供电"}}};
    for(int run=0;run<3;++run) {
        BenchmarkSession s;s.gameName="Analysis Fixture";s.resolution="2560x1440";s.graphicsPreset="Ultra";s.rayTracingPreset="Off";s.upscalingMethod="Off";s.upscalingQualityMode="Off";s.cpuName="Test CPU";s.gpuName="Test GPU";
        s.testTime=QDateTime::fromString(QString("2026-11-04T12:00:0%1.000Z").arg(run),Qt::ISODateWithMs);
        for(int i=0;i<300;++i)s.frames.push_back({double(i),run==0?50.0:run==1?20.0:(i%2?30.0:10.0)});
        if(run<2)for(int i=0,time=0;time<=6000;++i) {
            s.displayFrames.push_back({double(time),i%2!=0});
            time+=i%2?10+run*2:5+run;
        }
        s.result=BenchmarkAnalyzer().analyze(s.frames);s.captureWallDurationMs=16000;
        BenchmarkHardwareSeries temp{"gpu/temp","Test GPU","GPU温度","temperature",QString::fromUtf8("°C"),{}},clock{"gpu/clock","Test GPU","GPU频率","clock","MHz",{}};
        for(int i=0;i<15;++i){temp.points.push_back({double(i),double(40+i+run*2)});clock.points.push_back({double(i),double(1200+run*100+i*10)});}
        BenchmarkHardwareSeries cpu{"cpu/load","Test CPU","总占用","cpuLoad","%",{}},gpu{"gpu/load","Test GPU","GPU占用","gpuLoad","%",{}},vram{"gpu/vram","Test GPU","专用显存","vram","MiB",{}};
        for(int i=0;i<15;++i){cpu.points.push_back({double(i),double(20+i+run*7)});gpu.points.push_back({double(i),double(40+i+run*9)});vram.points.push_back({double(i),double(3000+i*20+run*600)});}
        auto cpuTemp=temp;cpuTemp.id="cpu/temp";cpuTemp.device="Test CPU";cpuTemp.label="CPU温度";s.hardwareSeries={temp,clock,cpu,gpu,vram,cpuTemp};ids.append(BenchmarkHistoryStore::fingerprint(s));
        history->save(s,{{"group","画质对照"},{"notes",QString("第%1次 · 固定分析夹具").arg(run+1)},{"events",events}});
    }
    check(wait([&]{return saved==3;})&&savedOk,"three fixture sessions and attachments save through the actual background worker");
    BenchmarkSession foreign;foreign.gameName="Other Fixture";foreign.testTime=QDateTime::fromString("2026-11-03T12:00:00.000Z",Qt::ISODateWithMs);
    foreign.frames={{0,10},{1,10},{2,10}};foreign.result=BenchmarkAnalyzer().analyze(foreign.frames);
    const auto foreignId=BenchmarkHistoryStore::fingerprint(foreign);history->save(foreign);
    check(wait([&]{return saved==4;})&&savedOk,"another game is present in the report catalog");QObject::disconnect(connection);
    experience->filter("Analysis Fixture","",0,"画质对照");
    check(wait([&]{return !experience->historyLoading()&&experience->total()==3;})&&experience->groups().contains("画质对照"),"history shows and filters saved run groups");
    experience->openHistory();
    check(wait([&]{return !experience->reportLoading()&&!experience->historyLoading()&&experience->currentReportId()==ids.back();})&&workspace.currentPage()==5,"history sidebar opens the newest saved report directly");
    check(workspace.grabWindow().save(QDir(captures).filePath("history-latest-report.png")),"newest report is shown without opening a modal history sheet");
    // 历史页滚动条必须覆盖右侧轨道；切页和滚动不能留下左上角的孤立滑块。
    auto* reportScroll=find("playerReportScroll");
    auto* reportView=find("quickHistoryReportView");
    auto* flick=reportScroll?reportScroll->property("contentItem").value<QQuickItem*>():nullptr;
    auto verticalBar=[](QQuickItem* parent)->QQuickItem* {
        if(!parent)return nullptr;
        // 只取此视口的滚动条，不能误取报告内部隐藏事件列表的滚动条。
        for(auto* child:parent->childItems())if(child->inherits("QQuickScrollBar") && child->property("orientation").toInt()==Qt::Vertical)return child;
        return nullptr;
    };
    for(int tab:{1,2,3}) {
        click("quickReportTab_"+QString::number(tab));polish();
        if(flick)flick->setProperty("contentY",0);settle(100);
        auto* bar=verticalBar(reportScroll);
        if(bar)std::cout<<"HISTORY_SCROLLBAR tab="<<tab<<" x="<<bar->x()<<" height="<<bar->height()<<" viewport="<<reportScroll->width()<<","<<reportScroll->height()<<std::endl;
        check(bar && reportScroll && bar->height()>=reportScroll->height()-4
              && bar->x()>=reportScroll->width()-bar->width()-2,
              "history vertical scrollbar occupies the right edge instead of a top-left dot");
        check(workspace.grabWindow().save(QDir(captures).filePath(QString("history-tab-%1-top.png").arg(tab))),"history tab top screenshot saved");
        const auto titleBefore=reportView?reportView->mapToScene(QPointF()):QPointF();
        const auto barBefore=bar?bar->mapToScene(QPointF()):QPointF();
        if(flick)flick->setProperty("contentY",qMin(120.0,qMax(0.0,flick->property("contentHeight").toDouble()-flick->height())));
        settle(150);
        check(bar && flick && reportView && flick->property("contentY").toDouble()>0
              && reportView->mapToScene(QPointF()).y()<titleBefore.y()
              && (bar->mapToScene(QPointF())-barBefore).manhattanLength()<.1
              && bar->property("position").toDouble()>0,
              "history content scrolls while its right scrollbar track stays attached and thumb advances");
        check(workspace.grabWindow().save(QDir(captures).filePath(QString("history-tab-%1-scrolled.png").arg(tab))),"history tab scrolled screenshot saved");
    }
    click("quickReportTab_0");if(flick)flick->setProperty("contentY",0);settle(100);
    check(find("quickNav_2") && find("quickNav_5") && find("quickNav_6") && !find("quickNav_3")
        && find("quickNav_2")->y() < find("quickNav_5")->y() && find("quickNav_5")->y() < find("quickNav_6")->y(),
        "monitoring, history and RTSS appear in order without a community entry");
    if(qEnvironmentVariableIsSet("FRAME_LAB_HISTORY_SCROLL_PROBE_ONLY"))return failures?1:0;
    check(click("quickReportTab_1")&&click("quickChooseCurrentReport")&&wait([&]{return !experience->historyLoading();}),"top-right report selector opens the local report catalog from hardware trends");
    auto* groupFilter=find("quickHistoryGroupFilter");
    if(groupFilter){groupFilter->setProperty("currentIndex",1);QMetaObject::invokeMethod(groupFilter,"activated",Q_ARG(int,1));}
    settle(300);check(groupFilter&&wait([&]{return !experience->historyLoading();})&&experience->total()==3,"report selector retains group filtering through the actual combo action");
    check(workspace.grabWindow().save(QDir(captures).filePath("history-report-picker.png")),"report selector and filters screenshot saved");
    check(click("quickPickReport_"+ids.front()),"top-right report picker selects an older report through its actual action");
    check(wait([&]{return !experience->reportLoading()&&!experience->historyLoading()&&experience->currentReportId()==ids.front();})&&experience->report().value("fps").toDouble()==20&&reportView&&reportView->property("currentTab").toInt()==1,"chosen older report updates its summary and keeps the hardware trends tab selected");
    check(click("quickChooseReferenceReports")&&wait([&]{return !experience->historyLoading();}),"same-game reference report picker is directly accessible");
    check(experience->total()==3&&!find("quickReferenceReport_"+foreignId),"reference picker excludes reports from a different game");
    check(click("quickReferenceReport_"+ids[1])&&wait([&]{return !experience->reportLoading();}),"report row overlay action loads all corresponding metrics directly");
    check(experience->reportFullyOverlaid(ids[1])&&experience->report().value("overlays").toList().size()==2,"one report-level action overlays FPS and every concrete sensor");
    auto sourceCount=[&](const QString& group,int sensor=0)->int {for(const auto& value:experience->report().value("hardwarePlots").toList())if(value.toMap().value("group")==group){const auto series=value.toMap().value("series").toList();return series.size()<=sensor?0:int(series[sensor].toMap().value("overlays").toList().size());}return 0;};
    check(sourceCount("temperature")==2&&sourceCount("temperature",1)==2&&sourceCount("clock")==2,"report-level overlay includes both GPU and CPU temperature independently");
    check(click("quickReferenceReport_"+ids[2])&&wait([&]{return !experience->reportLoading();})&&click("quickCloseReportPicker"),"two full reference reports are available for rendered hardware comparison");
    for(const auto& group:QStringList{"cpuLoad","gpuLoad","vram","temperature","clock"}) {
        auto* chart=reveal("hardwareTrendPlot_"+group);
        const auto lines=chart?jsVariant(chart->property("overlays")).toList():QVariantList{};
        const auto segments=chart?jsVariant(chart->property("segments")).toList():QVariantList{};
        QSet<int> sourceIds;QSet<int> firstY;
        for(const auto& segment:segments){const auto row=segment.toMap();sourceIds.insert(row.value("sourceIndex").toInt());const auto points=row.value("points").toList();if(!points.isEmpty())firstY.insert(qRound(points.first().toPointF().y()*100));}
        check(chart&&lines.size()==3&&sourceIds.size()==3&&firstY.size()==3,"each hardware plot receives three distinct report geometries rather than recoloring one curve");
        const auto image=workspace.grabWindow();const double scale=image.width()/double(workspace.width());
        QRect area;
        if(chart){const auto at=chart->mapToScene(QPointF(chart->property("leftEdge").toDouble()+5,28));area=QRect(qRound(at.x()*scale),qRound(at.y()*scale),qRound((chart->property("plotWidth").toDouble()-10)*scale),qRound((chart->property("plotHeight").toDouble()-4)*scale)).intersected(image.rect());}
        for(const auto& line:lines) {
            const QColor target(line.toMap().value("color").toString());int pixels=0;
            for(int y=area.top();y<=area.bottom();++y)for(int x=area.left();x<=area.right();++x){const auto color=image.pixelColor(x,y);if(std::abs(color.red()-target.red())<14&&std::abs(color.green()-target.green())<14&&std::abs(color.blue()-target.blue())<14)++pixels;}
            std::cout<<"HARDWARE_OVERLAY_PIXELS group="<<group.toStdString()<<" source="<<line.toMap().value("sourceIndex").toInt()<<" pixels="<<pixels<<std::endl;
            check(pixels>12,"each selected hardware report has an actual colored signal inside the rendered chart");
        }
        check(image.save(QDir(captures).filePath("hardware-three-sources-"+group+".png")),"three distinct hardware sources screenshot saved");
    }
    check(click("quickChooseReferenceReports")&&wait([&]{return !experience->historyLoading();})&&click("quickReferenceReport_"+ids[2])&&wait([&]{return !experience->reportLoading();}),"remove the second reference while keeping the first report-level selection");
    check(click("quickReferenceReport_"+ids[1])&&wait([&]{return !experience->reportLoading();})&&!experience->anyOverlay()&&click("quickCloseReportPicker"),"cancel report action removes its curves from all charts");
    check(click("quickToggleOverlay_temperature")&&wait([&]{return !experience->historyLoading();}),"curve overlay opens its own multi-select report picker without preselecting shared references");
    check(click("quickCurveReport_"+ids[1])&&click("quickCurveReport_"+ids[2])&&!experience->anyOverlay(),"checkbox draft accepts multiple reports without applying before confirmation");
    check(workspace.grabWindow().save(QDir(captures).filePath("curve-overlay-multiselect.png")),"metric-specific multi-select screenshot saved");
    check(click("quickConfirmCurveOverlay")&&wait([&]{return !experience->reportLoading();})&&sourceCount("temperature")==3&&sourceCount("temperature",1)==0&&sourceCount("clock")==0&&experience->report().value("overlays").toList().isEmpty(),"confirm adds two references only to GPU temperature and leaves CPU temperature, frequency and FPS untouched");
    auto* sensorSelector=reveal("hardwareCurveSelector_temperature");
    if(sensorSelector){sensorSelector->setProperty("currentIndex",1);QMetaObject::invokeMethod(sensorSelector,"activated",Q_ARG(int,1));}
    check(click("quickToggleOverlay_temperature")&&wait([&]{return !experience->historyLoading();})&&click("quickCurveReport_"+ids[1])&&click("quickConfirmCurveOverlay")&&wait([&]{return !experience->reportLoading();})&&sourceCount("temperature")==3&&sourceCount("temperature",1)==2,"switching the sensor selector edits CPU temperature without replacing GPU temperature references");
    check(click("quickClearOverlay_temperature")&&sourceCount("temperature")==3&&sourceCount("temperature",1)==0,"cancel beside CPU temperature affects only the selected sensor");
    sensorSelector=reveal("hardwareCurveSelector_temperature");if(sensorSelector){sensorSelector->setProperty("currentIndex",0);QMetaObject::invokeMethod(sensorSelector,"activated",Q_ARG(int,0));}
    check(click("quickToggleOverlay_temperature")&&wait([&]{return !experience->historyLoading();})&&click("quickCurveReport_"+ids[1])&&click("quickCloseReportPicker")&&sourceCount("temperature")==3,"canceling a revised draft preserves the previous committed curve references");
    check(click("quickToggleOverlay_clock")&&wait([&]{return !experience->historyLoading();})&&click("quickCurveReport_"+ids[2])&&click("quickConfirmCurveOverlay")&&wait([&]{return !experience->reportLoading();})&&sourceCount("clock")==2&&sourceCount("temperature")==3,"frequency selects a separate report subset without changing temperature");
    check(click("quickToggleOverlay_fps")&&wait([&]{return !experience->historyLoading();})&&click("quickCurveReport_"+ids[1])&&click("quickConfirmCurveOverlay")&&wait([&]{return !experience->reportLoading();})&&experience->report().value("overlays").toList().size()==2&&sourceCount("temperature")==3,"FPS has its own report multi-selection");
    check(click("quickChooseReferenceReports")&&wait([&]{return !experience->historyLoading();})&&click("quickReferenceReport_"+ids[1])&&wait([&]{return !experience->reportLoading();})&&click("quickCloseReportPicker")&&sourceCount("temperature")==3&&sourceCount("temperature",1)==2&&sourceCount("clock")==3,"adding a whole report preserves other individually selected references");
    check(click("quickChooseReferenceReports")&&wait([&]{return !experience->historyLoading();})&&click("quickReferenceReport_"+ids[1])&&wait([&]{return !experience->reportLoading();})&&click("quickCloseReportPicker")&&sourceCount("temperature")==2&&sourceCount("temperature",1)==0&&sourceCount("clock")==2&&experience->report().value("overlays").toList().isEmpty(),"removing a whole report removes only that report and preserves another local reference");
    experience->selectRange(1,4);check(wait([&]{return !experience->reportLoading()&&experience->report().value("rangeActive").toBool();})&&sourceCount("temperature")==2&&sourceCount("clock")==2&&experience->report().value("overlays").toList().isEmpty(),"concrete metric selections survive interval recomputation");
    experience->cancelSelection();check(wait([&]{return !experience->reportLoading()&&!experience->report().value("rangeActive").toBool();}),"history analysis can restore the original full range");
    check(click("quickClearOverlay_temperature")&&sourceCount("temperature")==0&&sourceCount("clock")==2,"clear beside one curve leaves the separate frequency selection intact");
    check(workspace.grabWindow().save(QDir(captures).filePath("history-hardware-partial-overlay.png")),"independent concrete hardware overlays screenshot saved");
    check(click("quickClearOverlay_clock")&&!experience->anyOverlay(),"clearing the last metric restores the primary-only report");
    experience->compare(ids);check(wait([&]{return !experience->reportLoading()&&experience->report().value("overlays").toList().size()==3;}),"comparison opens three actual saved curves");
    polish();auto* plot=reveal("quickReportSelectablePlot");check(plot && plot->property("overlays").toList().size()==3,"real QML plot receives three colored source curves");
    if(plot) {
        check(visual(plot,"plotReferencePath_maximum")&&visual(plot,"plotReferencePath_minimum")&&visual(plot,"plotReferencePath_average"),"FPS chart instantiates all three dashed reference paths");
        check(plot->property("displayedOverlays").toList().size()==2
            && visual(plot,"plotReferencePath_displayed_maximum")&&visual(plot,"plotReferencePath_displayed_minimum")
            && visual(plot,"plotReferencePath_displayed_average"),"history comparison renders both displayed curves and three displayed reference paths");
        const auto* recorded=find("quickCompareDisplayedFps_0");
        const auto* missing=find("quickCompareDisplayedFps_2");
        check(recorded&&recorded->property("text").toString().contains("最高 200.00 · 最低 100.00 · 平均")
            && missing&&missing->property("text").toString().contains("无有效采样"),
            "comparison includes displayed FPS statistics for measured runs and identifies legacy gaps");
        check(workspace.grabWindow().save(QDir(captures).filePath("three-run-overlay.png")),"three-run overlay screenshot saved");
    }
    auto toggleDisplayedFps=[&] {
        auto* button=reveal("quickShowDisplayedFps");
        if(!button || !button->isEnabled())return false;
        const bool before=button->property("checked").toBool();
        button->forceActiveFocus(Qt::TabFocusReason);
        QKeyEvent press(QEvent::KeyPress,Qt::Key_Space,Qt::NoModifier);
        QKeyEvent release(QEvent::KeyRelease,Qt::Key_Space,Qt::NoModifier);
        QCoreApplication::sendEvent(&workspace,&press);
        QCoreApplication::sendEvent(&workspace,&release);
        settle(150);
        return button->property("checked").toBool()!=before;
    };
    const auto shownPath=QDir(captures).filePath("three-run-share.png");
    const auto hiddenPath=QDir(captures).filePath("three-run-share-original-only.png");
    check(experience->saveReportImage(shownPath),"comparison image export includes the actual overlaid curves");
    const auto visibleBefore=plot?plot->property("displayedOverlays").toList():QVariantList{};
    const double combinedUpper=plot?plot->property("axisUpper").toDouble():0.0;
    auto* displayedToggle=find("quickShowDisplayedFps");
    check(displayedToggle && displayedToggle->property("checked").toBool(),"frame generation toggle defaults to showing display data");
    check(toggleDisplayedFps() && plot && plot->property("displayedOverlays").toList().isEmpty()
        && plot->property("overlays").toList().size()==3 && plot->property("axisUpper").toDouble()<combinedUpper
        && !find("plotReferencePath_displayed_average") && !find("quickCompareDisplayedFps_0")
        && experience->report().value("displayedOverlays").toList().size()==2,
        "unchecking hides display curves and statistics, rescales to original FPS and preserves comparison data");
    check(workspace.grabWindow().save(QDir(captures).filePath("three-run-original-only.png")),"original-only comparison screenshot saved");
    check(experience->saveReportImage(hiddenPath,false,false),"comparison image export respects the original-only option");
    const QColor displayedInk(visibleBefore.value(0).toMap().value("color").toString());
    auto hasDisplayStroke=[&](const QString& path) {
        const QImage image(path);
        const QRect area=QRect(180,250,1200,300).intersected(image.rect());
        for(int y=area.top();y<=area.bottom();++y)for(int x=area.left();x<=area.right();++x)
            if(image.pixelColor(x,y)==displayedInk)return true;
        return false;
    };
    check(displayedInk.isValid() && hasDisplayStroke(shownPath) && !hasDisplayStroke(hiddenPath),
        "PNG contains the displayed FPS stroke only when requested");
    experience->selectRange(1,4);check(wait([&]{return !experience->reportLoading()&&experience->report().value("rangeActive").toBool();}),"interval analysis works while three recordings remain overlaid");
    plot=reveal("quickReportSelectablePlot");check(plot && find("plotSelectionStartLabel")&&find("plotSelectionEndLabel"),"selected rectangle shows start and end labels in the actual chart");
    check(plot && plot->property("displayedOverlays").toList().isEmpty() && toggleDisplayedFps()
        && plot->property("displayedOverlays").toList().size()==2 && find("quickCompareDisplayedFps_0"),
        "selection retains the display option and rechecking restores display curves and range statistics");
    QVariant tick;
    const bool tickCalled=plot && QMetaObject::invokeMethod(plot,"timeTick",Q_RETURN_ARG(QVariant,tick),Q_ARG(QVariant,1.75));
    check(tickCalled&&tick.toString()=="1.75","short selected intervals retain distinct fractional-second axis labels");
    check(workspace.grabWindow().save(QDir(captures).filePath("selected-comparison.png")),"selected comparison with endpoint seconds screenshot saved");
    check(click("quickCancelRange")&&wait([&]{return !experience->reportLoading()&&!experience->report().value("rangeActive").toBool();})
        &&experience->report().value("curve").toMap().value("right").toDouble()>14.99,"cancel selection restores the entire pre-selection multi-run time span");
    experience->compare({ids.back(),ids.front()});
    check(wait([&]{return !experience->reportLoading() && experience->currentReportId()==ids.back();})
        && find("quickShowDisplayedFps"),"a generated reference alone enables the option for a legacy current report");
    experience->selectRange(7,8);
    check(wait([&]{return !experience->reportLoading() && experience->report().value("rangeActive").toBool();})
        && find("quickShowDisplayedFps") && experience->report().value("displayedOverlays").toList().isEmpty(),
        "an empty interval keeps the option while a selected reference has full-report display samples");
    experience->clearCurveOverlay("fps");
    settle(150);
    check(!find("quickShowDisplayedFps"),"removing the only FPS reference with display data hides the option");
    experience->showReport(ids.front());check(wait([&]{return !experience->reportLoading()&&experience->report().value("id")==ids.front();}),"a frame generated report opens in history");
    check(find("quickShowDisplayedFps"),"a current report with display samples offers the option by itself");
    auto* dualPlot=reveal("quickReportMetricPlot");
    if(dualPlot) {
        const auto series=jsVariant(dualPlot->property("segments")).toList();
        const auto rawPoints=series.value(0).toMap().value("points").toList();
        const auto displayPoints=series.value(1).toMap().value("points").toList();
        const double ceiling=dualPlot->property("axisUpper").toDouble();
        const double height=dualPlot->property("plotHeight").toDouble();
        const auto yFor=[&](double value){return 26+height*(1-value/ceiling);};
        check(ceiling>=200 && !rawPoints.isEmpty() && !displayPoints.isEmpty()
            && std::abs(rawPoints.first().toPointF().y()-yFor(20))<.01
            && std::abs(displayPoints.first().toPointF().y()-yFor(200))<.01,
            "metric comparison puts original 20 FPS and displayed 200 FPS on the same actual y axis");
        check(workspace.grabWindow().save(QDir(captures).filePath("same-report-dual-fps.png")),"shared FPS axis screenshot saved");
    } else check(false,"dual FPS metric plot is visible");
    experience->showReport(ids.back());check(wait([&]{return !experience->reportLoading()&&experience->report().value("id")==ids.back();}),"single report reopens its own saved context after comparison");polish();
    check(!find("quickClearRange"),"redundant full-curve button is removed from the report");
    auto* metricCard=reveal("quickReportMetricOverlay");
    const auto choices=metricCard?jsVariant(metricCard->property("choices")).toList():QVariantList{};
    const auto displayedChoice=std::find_if(choices.cbegin(),choices.cend(),[](const QVariant& option) {
        return option.toMap().value("id")=="displayedFps";
    });
    check(choices.size()==8 && displayedChoice!=choices.cend() && !displayedChoice->toMap().value("available").toBool(),
        "legacy report retains all hardware choices and marks its displayed FPS choice unavailable");
    check(click("quickChooseReportMetrics"),"metric chooser opens through the actual report UI");
    for(const auto& key:QStringList{"cpuLoad:cpu/load","gpuLoad:gpu/load","vram:gpu/vram","temperature:gpu/temp","clock:gpu/clock"}) {
        auto* option=find("quickReportMetricChoice_"+key);
        if(option&&!option->property("checked").toBool()){QMetaObject::invokeMethod(option,"toggle");QMetaObject::invokeMethod(option,"toggled");}
    }
    settle(200);
    check(metricCard&&jsVariant(metricCard->property("sources")).toList().size()==6,"checkboxes overlay all six metric families with distinct units");
    click("quickChooseReportMetrics");auto* metricPlot=reveal("quickReportMetricPlot");
    const auto* metricLegend=find("quickReportMetricLegend");
    const auto* metricSummary=find("quickReportMetricSummary");
    auto* metricRangeStart=find("quickReportMetricRangeStart");
    auto* metricRangeEnd=find("quickReportMetricRangeEnd");
    check(plot && metricPlot && metricLegend && metricSummary && metricRangeStart && metricRangeEnd
        && std::abs(metricPlot->height()-plot->height())<.01
        && metricLegend->mapToScene(QPointF()).y()<metricPlot->mapToScene(QPointF()).y()
        && metricSummary->mapToScene(QPointF()).y()>metricPlot->mapToScene(QPointF(0,metricPlot->height())).y()
        && metricRangeStart->mapToScene(QPointF()).y()>metricSummary->mapToScene(QPointF()).y(),
        "metric comparison uses the FPS chart height and orders its legend, chart, summary and range controls consistently");
    const auto geometry=metricPlot?jsVariant(metricPlot->property("segments")).toList():QVariantList{};
    bool inside=!geometry.isEmpty();
    for(const auto& segment:geometry)for(const auto& point:segment.toMap().value("points").toList()) {const auto p=point.toPointF();inside&=p.y()>=25.99&&p.y()<=26.01+metricPlot->property("plotHeight").toDouble();}
    check(metricPlot&&metricPlot->property("independentAxes").toBool()&&inside,"FPS percent temperature memory and MHz each render within their own valid scale");
    auto* metricAxis=find("quickReportMetricAxis");
    if(metricAxis){metricAxis->setProperty("currentIndex",5);QMetaObject::invokeMethod(metricAxis,"activated",Q_ARG(int,5));}settle(100);
    check(metricPlot&&jsVariant(metricPlot->property("curve")).toMap().value("unit")=="MHz"&&geometry==jsVariant(metricPlot->property("segments")).toList(),"switching focus to MHz updates axis and statistics without moving the other curves");
    check(workspace.grabWindow().save(QDir(captures).filePath("same-report-overlay.png")),"same-report six-metric overlay screenshot saved");
    if(metricPlot) {
        const auto position=metricPlot->mapToScene(QPointF(metricPlot->property("leftEdge").toDouble()+metricPlot->property("plotWidth").toDouble()*2.2/16,100));
        QMouseEvent move(QEvent::MouseMove,position,workspace.mapToGlobal(position.toPoint()),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QCoreApplication::sendEvent(&workspace,&move);settle(120);
    }
    check(metricPlot&&std::abs(metricPlot->property("inspectedSeconds").toDouble()-2.2)<.02,"hovering the actual combined plot publishes its common time cursor");
    settings->setDarkMode(true);settle(200);
    check(metricPlot&&jsVariant(metricPlot->property("segments")).toList().size()>=6,"dark combined plot retains all six independently scaled metric paths");
    check(workspace.grabWindow().save(QDir(captures).filePath("same-report-overlay-dark.png")),"dark combined plot and cursor readings screenshot saved");
    settings->setDarkMode(false);settle(150);
    QVariant nearest;
    const auto sensor=experience->report().value("hardwarePlots").toList()[4].toMap().value("series").toList()[0].toMap().value("curve");
    check(metricCard&&QMetaObject::invokeMethod(metricCard,"sampleAt",Q_RETURN_ARG(QVariant,nearest),Q_ARG(QVariant,sensor),Q_ARG(QVariant,2.2))&&jsVariant(nearest).toMap().value("y").toDouble()==1420,"cursor reads a real nearest MHz sample without interpolation");
    const QVariantList gapPoints{QVariantMap{{"x",0},{"y",20}},QVariantMap{{"x",1},{"y",QVariant()}},QVariantMap{{"x",2},{"y",40}}};
    const QVariantMap gap{{"points",gapPoints}};
    nearest={};QMetaObject::invokeMethod(metricCard,"sampleAt",Q_RETURN_ARG(QVariant,nearest),Q_ARG(QVariant,gap),Q_ARG(QVariant,.5));
    check(nearest.isNull()||!nearest.isValid(),"cursor preserves missing hardware intervals rather than bridging them");
    const auto metricChoice=metricCard?jsVariant(metricCard->property("selectedIds")):QVariant{};
    const auto metricFocus=metricCard?metricCard->property("focusId"):QVariant{};
    const auto fullMetricRange=metricPlot?jsVariant(metricPlot->property("curve")).toMap():QVariantMap{};
    check(!find("quickReportMetricCancelRange"),"metric comparison hides cancel when no range is selected");
    auto* metricApply=find("quickReportMetricApplyRange");
    check(metricApply && !metricApply->isEnabled(),"metric comparison validates both time fields before analysis");
    if(metricRangeStart && metricRangeEnd){metricRangeStart->setProperty("text","1.000");metricRangeEnd->setProperty("text","4.000");}
    check(click("quickReportMetricApplyRange") && wait([&]{return !experience->reportLoading()&&experience->report().value("rangeActive").toBool();})
        && metricCard && jsVariant(metricCard->property("selectedIds"))==metricChoice && find("quickReportMetricCancelRange"),
        "metric time fields apply a range, keep checked curves and expose the cancel button");
    check(workspace.grabWindow().save(QDir(captures).filePath("metric-comparison-selected-range.png")),
        "metric comparison screenshot includes the cancel range control");
    const bool canceled=click("quickReportMetricCancelRange")
        && wait([&]{return !experience->reportLoading()&&!experience->report().value("rangeActive").toBool();});
    const auto restoredMetricRange=metricPlot?jsVariant(metricPlot->property("curve")).toMap():QVariantMap{};
    check(canceled && metricCard && metricPlot && reportView && reportView->property("currentTab").toInt()==2
        && jsVariant(metricCard->property("selectedIds"))==metricChoice && metricCard->property("focusId")==metricFocus
        && !find("quickReportMetricCancelRange") && !metricPlot->property("hasSelection").toBool()
        && restoredMetricRange.value("left")==fullMetricRange.value("left")
        && restoredMetricRange.value("right")==fullMetricRange.value("right"),
        "metric cancel restores the full time axis and keeps the tab, curves and axis choice");
    auto* groupField=reveal("quickReportGroup");auto* notesField=find("quickReportNotes");
    check(groupField&&notesField&&groupField->property("text")=="画质对照","saved annotations appear in actual editable report fields");
    if(groupField&&notesField){groupField->setProperty("text","驱动复测");notesField->setProperty("text","修改后的场景备注");}
    check(click("quickSaveRunContext")&&wait([&]{return !experience->contextSaving()&&!experience->reportLoading()&&experience->report().value("context").toMap().value("group")=="驱动复测";}),"save annotation button updates local group and report without replacing raw frames");
    check(experience->report().value("context").toMap().value("events").toList().size()==3&&experience->report().value("frames").toInt()==300,"annotation editing preserves all original frames and timeline events");
    check(experience->report().value("groupStatistics").toMap().value("count").toInt()==1,"moving a run to a different group recalculates same-group statistics");
    auto* timeline=reveal("quickTestEventTimeline");check(timeline&&find("quickEventList")&&find("quickEventList")->property("count").toInt()==3,"virtualized timeline displays stored event entries");
    check(workspace.grabWindow().save(QDir(captures).filePath("event-timeline.png")),"event timeline screenshot saved");
    std::function<QQuickItem*(QQuickItem*)> eventButton=[&](QQuickItem* parent)->QQuickItem* {
        if(!parent)return nullptr;
        if(parent->property("text").toString()==QStringLiteral("2.000 秒 · 切出游戏") && parent->isVisible())return parent;
        for(auto* child:parent->childItems())if(auto* found=eventButton(child))return found;return nullptr;
    };
    auto* event=eventButton(timeline);
    check(event&&QMetaObject::invokeMethod(event,"clicked")&&wait([&]{const auto range=experience->report().value("selection").toMap();
        return !experience->reportLoading()&&range.value("active").toBool()&&std::abs(range.value("to").toDouble()-3.8)<1e-9;}),"clicking an actual event analyzes nearby frames using its recorded frame clock");
    experience->cancelSelection();check(wait([&]{return !experience->reportLoading()&&!experience->report().value("selection").toMap().value("active").toBool();}),"event navigation can return to the original full recording");
    reveal("hardwareTrendCard_temperature");auto* hardware=find("hardwareTrendCard_temperature");
    auto signalPixels=[&]() {
        if(!hardware)return 0;
        std::function<QQuickItem*(QQuickItem*)> plotItem=[&](QQuickItem* parent)->QQuickItem* {
            if(parent->property("plotWidth").isValid())return parent;
            for(auto* child:parent->childItems())if(auto* found=plotItem(child))return found;return nullptr;
        };
        auto* chart=plotItem(hardware);if(!chart)return 0;
        const auto image=workspace.grabWindow();const double scale=image.width()/double(workspace.width());
        const QPointF origin=chart->mapToScene(QPointF(chart->property("leftEdge").toDouble()+5,28));
        const QRect area(qRound(origin.x()*scale),qRound(origin.y()*scale),qRound((chart->property("plotWidth").toDouble()-10)*scale),qRound((chart->property("plotHeight").toDouble()-4)*scale));
        int pixels=0;const QColor target("#d18a54");
        const auto clipped=area.intersected(image.rect());
        for(int y=clipped.top();y<=clipped.bottom();++y)for(int x=clipped.left();x<=clipped.right();++x){const auto c=image.pixelColor(x,y);
            if(std::abs(c.red()-target.red())<18 && std::abs(c.green()-target.green())<18 && std::abs(c.blue()-target.blue())<18)++pixels;}
        std::cout<<"HARDWARE_SIGNAL_PIXELS "<<pixels<<std::endl;return pixels;
    };
    check(hardware&&visual(hardware,"plotReferencePath_maximum")&&visual(hardware,"plotReferencePath_average"),"hardware chart instantiates the same reference-line convention");
    check(signalPixels()>20,"light hardware plot contains its actual colored signal beyond reference labels");
    check(workspace.grabWindow().save(QDir(captures).filePath("hardware-references.png")),"hardware reference screenshot saved");
    settings->setDarkMode(true);settings->setAccentColor(QColor("#2aa695"));settle(300);workspace.grabWindow();
    check(signalPixels()>20,"dark hardware plot retains its actual colored signal after switching theme");
    check(workspace.grabWindow().save(QDir(captures).filePath("hardware-dark.png")),"dark theme hardware reference screenshot saved");
    settings->setDarkMode(false);settings->setAccentColor(QColor("#916acb"));
    BenchmarkSession archive;archive.gameName="Analysis Fixture";archive.testTime=QDateTime::fromString("2026-11-04T12:00:09.000Z",Qt::ISODateWithMs);
    archive.resolution="2560x1440";archive.graphicsPreset="Ultra";archive.cpuName="Test CPU";archive.gpuName="Test GPU";
    archive.rayTracingPreset="Off";archive.upscalingMethod="Off";archive.upscalingQualityMode="Off";
    for(int i=0;i<300;++i)archive.frames.push_back({double(i),50.0});archive.result=BenchmarkAnalyzer().analyze(archive.frames);
    bool archiveSaved=false;
    const auto archiveConnection=QObject::connect(history,&MySqlHistoryWorker::saveFinished,&workspace,[&](bool ok,const QString&){archiveSaved=ok;});history->save(archive);
    check(wait([&]{return archiveSaved;}),"legacy-style report without hardware samples saves in isolated history");QObject::disconnect(archiveConnection);
    experience->showReport(ids.front());check(wait([&]{return !experience->reportLoading();}),"primary hardware report reopens before missing-data comparison");
    check(click("quickToggleOverlay_temperature")&&wait([&]{return !experience->historyLoading();})&&click("quickCurveReport_"+BenchmarkHistoryStore::fingerprint(archive))&&click("quickConfirmCurveOverlay")&&wait([&]{return !experience->reportLoading()&&experience->curveReferences("temperature|gpu/temp").contains(BenchmarkHistoryStore::fingerprint(archive));}),"missing hardware reference follows the same real selection and confirmation path");
    reveal("hardwareTrendCard_temperature");auto* missingChart=find("hardwareTrendPlot_temperature");auto* missingNotice=find("hardwareOverlayNotice_temperature");
    const auto missingSegments=missingChart?jsVariant(missingChart->property("segments")).toList():QVariantList{};
    check(missingChart&&jsVariant(missingChart->property("overlays")).toList().isEmpty()&&!missingSegments.isEmpty()&&QColor(missingSegments.first().toMap().value("color").toString())==QColor("#d18a54")&&missingNotice&&!missingNotice->property("text").toString().isEmpty(),"reference without saved hardware shows an explanation and preserves the original signal color");
    check(workspace.grabWindow().save(QDir(captures).filePath("hardware-missing-reference.png")),"missing hardware notice and unchanged single signal screenshot saved");
    return failures?1:0;
}
