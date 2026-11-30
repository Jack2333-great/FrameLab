#pragma once
#include "../mainwindow.h"
#include "AppSettings.h"
#include "overlay/OverlayController.h"
#include "overlay/GlobalHotkeyManager.h"
#include <QApplication>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QTimer>
#include <cmath>

// 只协调玩家已有录制入口：倒计时结束后仍等待配置和第一帧，不自行创建采集器或保存另一份记录。
class RecordingShortcutController : public QObject
{
public:
    RecordingShortcutController(MainWindow* owner,AppSettings* settings,bool nativeEnabled=true)
        :owner(owner),preferences(settings),nativeEnabled(nativeEnabled)
    {
        overlay=owner->findChild<OverlayController*>();
        connect(&hotkey,&GlobalHotkeyManager::toggleRecordingRequested,this,[this]{toggle();});
        connect(settings,&AppSettings::changed,this,[this]{configure();});
        connect(settings,&AppSettings::recordingCancelRequested,this,[this]{if(countingDown())cancel("已取消开始录制");});
        connect(settings,&AppSettings::recordingBindingChanged,this,[this]{
            if(preferences->recordingBinding()) {
                if(this->owner->playerBusy() || countingDown()){preferences->cancelRecordingBinding();emit preferences->message("请先结束测试或取消倒计时，再绑定快捷键。");return;}
                hotkey.stop();if(this->nativeEnabled && overlay)overlay->suspendHotkeys(true);
            } else {
                if(this->nativeEnabled && overlay)overlay->suspendHotkeys(false);
                configured.clear();configure();
            }
        });
        connect(settings,&AppSettings::recordingShortcutCheckRequested,this,[this](const QString& candidate){
            QString error=GlobalHotkeyManager::reservedRecordingShortcut(candidate);bool ok=error.isEmpty();
            if(ok && overlay && (candidate==overlay->settings().toggleOverlayShortcut || candidate==overlay->settings().toggleEditShortcut)){ok=false;error="与软件的悬浮窗快捷键冲突。";}
            if(ok && !(this->nativeEnabled && !preferences->recordingBinding() && candidate==configured))ok=GlobalHotkeyManager::probeRecordingShortcut(candidate,&error);
            preferences->setShortcutDraftResult(ok,ok?"未检测到系统保留或已注册组合冲突，可以绑定。":error);
        });
        connect(owner,&MainWindow::playerStateChanged,this,[this]{refresh();});
        connect(qApp,&QApplication::applicationStateChanged,this,[this](Qt::ApplicationState state){if(state!=Qt::ApplicationActive)preferences->cancelRecordingBinding();});
        connect(&timer,&QTimer::timeout,this,[this]{tick();});timer.start(100);
        configure();
    }
    ~RecordingShortcutController() override {if(overlay)overlay->setRecordingStatus({});}
    bool countingDown() const {return countdownClock.isValid();}
    // 隔离验收实例默认不占用正式实例的快捷键；指定独立组合后可显式注册以验证原生事件链。
    void enableNativeRegistration(){nativeEnabled=true;configured.clear();configure();}
    void toggle()
    {
        if(preferences->recordingBinding())return;
        if(owner->playerFinalizing())return;
        if(countingDown()){cancel("已取消开始录制");return;}
        if(owner->playerBusy()){owner->stopPlayerTest();refresh();return;}
        // 前台有RTSS 3D证据时跟随当前游戏；否则沿用用户已经选择的目标。
        if(overlay) {
            const auto candidate=overlay->monitoringDetection();
            if(candidate.processId && candidate.window.foreground && candidate.rtssTracked && candidate.confidence>=70
                && owner->playerTarget().compare(candidate.processName,Qt::CaseInsensitive))
                owner->selectPlayerGame(candidate.processName,candidate.window.title.left(160));
        }
        target=owner->playerTarget();const auto window=GameWindowLocator().findBestMatch(target);
        if(target.isEmpty() || !window.processId || !GameWindowLocator::processRunning(window.processId)) {
            notify("请先选择正在运行的游戏，再使用录制快捷键。");return;
        }
        targetPid=window.processId;seconds=preferences->recordingCountdown();lastCount=-1;
        countdownClock.start();tick();
    }
    void cancel(const QString& text)
    {
        countdownClock.invalidate();notify(text);if(preferences->recordingSounds())QApplication::beep();
    }
private:
    MainWindow* owner;AppSettings* preferences;OverlayController* overlay=nullptr;
    GlobalHotkeyManager hotkey;
    QTimer timer;QElapsedTimer countdownClock,noticeClock;
    QString configured,status,target,notice;
    quint32 targetPid=0;int seconds=0,lastCount=-1;
    bool nativeEnabled=true,configuring=false,wasRecording=false,starting=false;
    void configure()
    {
        if(configuring || preferences->recordingBinding() || configured==preferences->recordingShortcut())return;
        configuring=true;QString error;const auto desired=preferences->recordingShortcut();
        if(!nativeEnabled) {configured=desired;status="快捷键由正式运行实例管理";}
        else if(hotkey.configureRecording(desired,&error)){configured=desired;status="录制快捷键已启用："+desired;}
        else {
            status=error;
            if(!configured.isEmpty()){hotkey.configureRecording(configured);preferences->setRecordingShortcut(configured);status+=" 仍使用 "+configured;}
            emit preferences->message(status);
        }
        configuring=false;refresh();
    }
    void notify(const QString& text){notice=text;noticeClock.restart();emit preferences->message(text);refresh();}
    void tick()
    {
        if(countingDown()) {
            if(owner->playerFinalizing() || (!starting && owner->playerBusy())) {countdownClock.invalidate();refresh();return;}
            if(owner->playerTarget()!=target || !GameWindowLocator::processRunning(targetPid)){cancel("目标游戏已变化，已取消开始录制");return;}
            const int remaining=qMax(0,int(std::ceil((seconds*1000-countdownClock.elapsed())/1000.0)));
            if(remaining>0) {
                if(remaining!=lastCount){lastCount=remaining;if(preferences->recordingSounds())QApplication::beep();}
                refresh();return;
            }
            countdownClock.invalidate();starting=true;owner->startPlayerTest();starting=false;
        }
        refresh();
    }
    void refresh()
    {
        const bool recording=owner->playerRecording();
        if(recording!=wasRecording) {
            wasRecording=recording;
            if(preferences->recordingSounds()) {
                QApplication::beep();if(recording)QTimer::singleShot(120,this,[this]{if(preferences->recordingSounds())QApplication::beep();});
            }
            if(!recording){notice="录制已结束";noticeClock.restart();}
        }
        QString hint,osd;
        if(recording && owner->playerRecordingStalled()) {
            hint=owner->playerState();osd="WAIT FRAME";
        } else if(recording) {
            const auto seconds=owner->playerRecordingMilliseconds()/1000;
            const auto elapsed=QString("%1:%2").arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0'));
            hint="正在录制 "+elapsed+" · "+preferences->recordingShortcut()+" 结束";osd=elapsed;
        } else if(countingDown()) {
            hint=QString("%1 秒后开始 · 再按 %2 取消").arg(qMax(1,lastCount)).arg(preferences->recordingShortcut());
            osd=QString("START %1").arg(qMax(1,lastCount));
        } else if(owner->playerBusy()){hint=owner->playerState();osd=owner->playerFinalizing()?"SAVING":"WAIT";}
        else if(noticeClock.isValid() && noticeClock.elapsed()<4000){hint=notice;osd="STOP";}
        else hint=preferences->recordingShortcut()+" 开始 / 结束录制";
        preferences->setRecordingStatus(status,hint,countingDown());if(overlay)overlay->setRecordingStatus(osd);
    }
};
