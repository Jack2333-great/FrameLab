#pragma once
#include "ui/RecordingShortcutController.h"
#include "ui/PlayerExperience.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/BenchmarkSelection.h"
#include <QQmlContext>
#include <QProcess>
#include <QMouseEvent>

// 显式验收入口：仅启动本项目FrameTestGame，使用临时历史，不操作商业游戏或正式数据。
static int recordingSelectionIntegrationProbe(QuickWorkspaceWindow& workspace,const QString& captures)
{
    int failures=0;
    auto check=[&](bool ok,const char* text){std::cout<<(ok?"PASS ":"FAIL ")<<text<<std::endl;failures+=!ok;};
    auto wait=[&](const std::function<bool()>& ready,int timeout=18000){QElapsedTimer t;t.start();while(!ready() && t.elapsed()<timeout){QApplication::processEvents();QThread::msleep(10);}return ready();};
    auto settle=[&](int ms){QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();};
    std::function<QQuickItem*(QQuickItem*,const QString&)> visual=[&](QQuickItem* parent,const QString& name)->QQuickItem* {
        if(parent->objectName()==name && parent->window()==&workspace && parent->width()>0)return parent;
        for(auto* child:parent->childItems())if(auto* found=visual(child,name))return found;
        return nullptr;
    };
    QDir().mkpath(captures);
    auto* owner=workspace.businessController();auto* controls=workspace.recordingShortcuts();
    auto* settings=qobject_cast<AppSettings*>(workspace.rootContext()->contextProperty("workspaceSettings").value<QObject*>());
    auto* experience=qobject_cast<PlayerExperience*>(workspace.rootObject()->property("playerExperience").value<QObject*>());
    if(!owner || !controls || !settings || !experience)return 1;
    settings->setRecordingSounds(false);settings->setRecordingShortcut("Ctrl+Alt+Shift+F8");settings->setRecordingCountdown(3);
    controls->enableNativeRegistration();
    check(settings->recordingShortcutStatus().contains("已启用"),"isolated recording shortcut registers with Windows");
    workspace.raise();workspace.requestActivate();settle(300);
    settings->beginRecordingBinding();settings->previewRecordingShortcut("Meta+L");
    check(!settings->shortcutDraftValid() && settings->shortcutDraftStatus().contains("系统"),"live registered shortcut editor identifies system-reserved combinations");
    settings->previewRecordingShortcut("Ctrl+Alt+Shift+F8");settings->applyRecordingBinding();
    check(!settings->recordingBinding() && settings->recordingShortcutStatus().contains("已启用"),"finishing key capture restores the actual native registration");
    owner->setPlayerDraft("真实事件验收","快捷键录制与窗口状态事件");
#ifdef Q_OS_WIN
    const bool blocked=RegisterHotKey(nullptr,0x46A4,MOD_CONTROL|MOD_ALT|MOD_SHIFT|MOD_NOREPEAT,VK_F7);
    if(blocked) {
        settings->setRecordingShortcut("Ctrl+Alt+Shift+F7");
        check(settings->recordingShortcut()=="Ctrl+Alt+Shift+F8" && settings->recordingShortcutStatus().contains("仍使用"),"conflicting shortcut preserves the previous working combination");
        UnregisterHotKey(nullptr,0x46A4);
    }
#endif
    QProcess game;game.setProgram(QCoreApplication::applicationDirPath()+"/FrameTestGame.exe");game.setArguments({"--fps","60","--seconds","60"});game.start();
    check(game.waitForStarted(3000),"owned OpenGL test game starts");
    check(wait([&]{return GameWindowLocator().findBestMatch("FrameTestGame.exe").processId==game.processId();}),"test game window is identified without modifying display settings");
    owner->selectPlayerGame("FrameTestGame.exe","FrameTestGame · 快捷录制验收");
    auto* environment=owner->findChild<BenchmarkEnvironmentWidget*>();
    check(wait([&]{return !environment->isConfigurationPending();}),"configuration finishes before the recording start path");
    auto press=[] {
#ifdef Q_OS_WIN
        PostThreadMessageW(GetCurrentThreadId(),WM_HOTKEY,0x46A3,MAKELPARAM(MOD_CONTROL|MOD_ALT|MOD_SHIFT,VK_F8));
#endif
    };
    press();check(wait([&]{return controls->countingDown();},2000),"native hotkey event begins countdown");
    settle(200);check(settings->recordingPreparing() && !owner->playerRecording(),"countdown never records frames prematurely");
    check(workspace.grabWindow().save(QDir(captures).filePath("recording-countdown.png")),"countdown UI screenshot saved");
    press();check(wait([&]{return !controls->countingDown();},2000) && !owner->playerRecording(),"second hotkey cancels countdown without starting capture");
    press();const bool started=wait([&]{return owner->playerRecording();},22000);
    check(started,"native hotkey countdown reaches real PresentMon recording");
    if(!started) {
        std::cout<<"START_FAILURE target="<<owner->playerTarget().toStdString()<<" state="<<owner->playerState().toStdString()
            <<" shortcut="<<settings->recordingHint().toStdString()<<std::endl;
        owner->stopPlayerTest();game.terminate();if(!game.waitForFinished(3000)){game.kill();game.waitForFinished(1000);}
        return 1;
    }
    if(owner->playerRecording()) {
        settle(6000);
#ifdef Q_OS_WIN
        const auto ownWindow=GameWindowLocator().findBestMatch("FrameTestGame.exe");
        std::cout<<"EVENT_WINDOW pid="<<ownWindow.processId<<" hwnd="<<ownWindow.nativeHandle<<" expected="<<game.processId()<<std::endl;
        ShowWindowAsync(reinterpret_cast<HWND>(ownWindow.nativeHandle),SW_MINIMIZE);settle(1100);
        std::cout<<"EVENT_MINIMIZED "<<IsIconic(reinterpret_cast<HWND>(ownWindow.nativeHandle))<<std::endl;
        ShowWindowAsync(reinterpret_cast<HWND>(ownWindow.nativeHandle),SW_RESTORE);SetForegroundWindow(reinterpret_cast<HWND>(ownWindow.nativeHandle));settle(900);
        // 自动化没有用户点击产生的激活令牌；仅临时连接自有测试窗口的输入线程，验证真实前台句柄变化。
        const auto foregroundThread=GetWindowThreadProcessId(GetForegroundWindow(),nullptr);
        const bool attached=foregroundThread!=GetCurrentThreadId() && AttachThreadInput(GetCurrentThreadId(),foregroundThread,TRUE);
        SetForegroundWindow(reinterpret_cast<HWND>(workspace.winId()));
        if(attached)AttachThreadInput(GetCurrentThreadId(),foregroundThread,FALSE);
        settle(1100);
        DWORD foregroundPid=0;GetWindowThreadProcessId(GetForegroundWindow(),&foregroundPid);
        check(foregroundPid==GetCurrentProcessId(),"owned fixture really switches foreground to the analyzer");
#endif
        auto* overlay=owner->findChild<OverlayController*>();bool rec=false;
        for(const auto& item:overlay->previewItems())if(item.id=="recording.status")rec=item.label=="REC" && item.value.contains(':');
        check(rec && settings->recordingHint().contains("正在录制"),"recording duration is published to the same RTSS and preview item model");
        check(workspace.grabWindow().save(QDir(captures).filePath("recording-active.png")),"active recording screenshot saved");
    }
    press();check(wait([&]{return !owner->playerBusy() && owner->playerHasResult();},15000),"native stop finalizes and saves the complete recording");
    const auto original=owner->playerResult();const auto id=BenchmarkHistoryStore::fingerprint(original);
    const auto context=owner->playerResultContext();bool minimized=false,restored=false,focus=false,power=false;
    std::cout<<"RECORDED_CONTEXT "<<QJsonDocument::fromVariant(context).toJson(QJsonDocument::Compact).constData()<<std::endl;
    for(const auto& value:context.value("events").toList()) {const auto kind=value.toMap().value("kind").toString();minimized|=kind=="minimized";restored|=kind=="restored";focus|=kind=="focus_lost" || kind=="focus_gained";power|=kind.startsWith("power_");}
    check(context.value("group")=="真实事件验收" && context.value("notes")=="快捷键录制与窗口状态事件","shortcut recording freezes the shared note and group draft");
    check(minimized && restored && focus && power,"real owned game capture records minimize restore focus and observed power state events");
    check(original.dataSource==BenchmarkDataSource::PresentMon && original.frames.size()>30,"capture fixture contains actual PresentMon events rather than simulated performance");
    check(wait([&]{return !experience->reportLoading() && !experience->report().isEmpty();}),"finished record opens in the actual report");
    const double duration=experience->report().value("duration").toDouble();
    experience->selectRange(duration*.2,duration*.8);
    check(wait([&]{return !experience->reportLoading() && experience->report().value("selection").toMap().value("active").toBool();}),"saved recording is analyzed over a selected time range");
    auto selected=experience->report().value("selection").toMap();const auto expected=BenchmarkSelection::analyze(original,duration*.2,duration*.8);
    check(selected.value("frames")==expected.value("frames") && selected.value("frames").toInt()<int(original.frames.size())
        && std::abs(selected.value("fps").toDouble()-expected.value("fps").toDouble())<1e-9,"interval metrics match analysis of the selected original frames");
    check(id==BenchmarkHistoryStore::fingerprint(owner->playerResult()),"selection leaves the full completed record unchanged");
    // 测试游戏覆盖工作台时Qt会暂停该窗口的polish；先恢复可见窗口并完成一次布局，才读取滚动几何。
    workspace.raise();workspace.requestActivate();settle(300);workspace.grabWindow();settle(100);
    auto* fromField=visual(workspace.contentItem(),"quickRangeStart");auto* toField=visual(workspace.contentItem(),"quickRangeEnd");
    check(fromField && toField && std::abs(fromField->property("text").toString().toDouble()-selected.value("from").toDouble())<.0006
        && std::abs(toField->property("text").toString().toDouble()-selected.value("to").toDouble())<.0006,
        "visible range inputs synchronize with the selected report after asynchronous analysis");
    if(auto* scroll=visual(workspace.contentItem(),"playerReportScroll")) {
        if(auto* flick=qobject_cast<QQuickItem*>(scroll->property("contentItem").value<QObject*>())) {
            if(auto* card=visual(workspace.contentItem(),"quickRangeAnalysis")) {
                const double maximum=qMax(0.0,flick->property("contentHeight").toDouble()-flick->property("height").toDouble());
                const double destination=qBound(0.0,card->mapToItem(flick,QPointF()).y()+flick->property("contentY").toDouble()-80,maximum);
                const bool written=flick->setProperty("contentY",destination);
                std::cout<<"REPORT_SCROLL class="<<flick->metaObject()->className()<<" maximum="<<maximum<<" target="<<destination<<" written="<<written<<" actual="<<flick->property("contentY").toDouble()<<" cardY="<<card->y()<<" visible="<<card->isVisible()
                    <<" contentHeight="<<flick->property("contentHeight").toDouble()<<" viewport="<<flick->height()<<" scroll="<<scroll->height()<<" card="<<card->width()<<"x"<<card->height()
                    <<" parent="<<card->parentItem()->metaObject()->className()<<" parentHeight="<<card->parentItem()->height()<<" sceneY="<<card->mapToScene(QPointF()).y()<<std::endl;
                for(auto* item=flick;item;item=item->parentItem())std::cout<<"PARENT "<<item->metaObject()->className()<<" "<<item->objectName().toStdString()<<" "<<item->width()<<"x"<<item->height()<<" y="<<item->y()<<std::endl;
                check(card->isVisible() && written && destination>0,"selected interval card participates in the actual scrollable report");
            }else check(false,"selected interval card exists in the visible scene");
        }else check(false,"report has a scrollable content item");
    }else check(false,"report scroll view exists in the visible scene");
    settle(300);check(workspace.grabWindow().save(QDir(captures).filePath("selection-report.png")),"selected report UI screenshot saved");
    check(experience->saveReportImage(QDir(captures).filePath("selection-share.png"),true),"selected report exports a separately labelled analysis image");
    check(experience->saveReportImage(QDir(captures).filePath("full-share.png")),"full-record share image remains available after selection");
    experience->zoom(0,0);
    check(wait([&]{return !experience->reportLoading() && !experience->report().value("selection").toMap().value("active").toBool();})
        && experience->report().value("frames").toInt()==int(original.frames.size()),"clearing selection restores the full recording view");
    if(auto* scroll=visual(workspace.contentItem(),"playerReportScroll")) {
        if(auto* flick=qobject_cast<QQuickItem*>(scroll->property("contentItem").value<QObject*>())) {
            if(auto* plot=visual(workspace.contentItem(),"quickReportSelectablePlot")) {
                const double maximum=qMax(0.0,flick->property("contentHeight").toDouble()-flick->property("height").toDouble());
                flick->setProperty("contentY",qBound(0.0,plot->mapToItem(flick,QPointF()).y()+flick->property("contentY").toDouble()-40,maximum));settle(250);
                const double width=plot->property("plotWidth").toDouble(),left=plot->property("leftEdge").toDouble();
                const auto a=plot->mapToScene(QPointF(left+width*.25,100)),b=plot->mapToScene(QPointF(left+width*.75,100));
                auto mouse=[&](QEvent::Type type,const QPointF& position,Qt::MouseButton button,Qt::MouseButtons buttons) {
                    QMouseEvent event(type,position,workspace.mapToGlobal(position.toPoint()),button,buttons,Qt::NoModifier);
                    QCoreApplication::sendEvent(&workspace,&event);
                };
                mouse(QEvent::MouseButtonPress,a,Qt::LeftButton,Qt::LeftButton);
                mouse(QEvent::MouseMove,b,Qt::NoButton,Qt::LeftButton);
                mouse(QEvent::MouseButtonRelease,b,Qt::LeftButton,Qt::NoButton);
                check(wait([&]{return !experience->reportLoading() && experience->report().value("selection").toMap().value("active").toBool();}),"dragging the real QML plot selects and recalculates an interval");
            }
        }
    }
    const auto before=experience->report();experience->selectRange(duration+1,duration+2);settle(50);
    check(experience->report()==before,"invalid selection never replaces a usable report");
    game.terminate();if(!game.waitForFinished(3000)){game.kill();game.waitForFinished(1000);}
    check(game.state()==QProcess::NotRunning,"owned test game exits after verification");
    return failures?1:0;
}
