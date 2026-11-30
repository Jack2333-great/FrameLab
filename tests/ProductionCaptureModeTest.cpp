#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "mainwindow.h"
#include "ui/QuickWorkspaceWindow.h"
#include "ui/AppSettings.h"
#include <QSystemTrayIcon>
#include "ui/QuickBusinessBridge.h"
#include "ui/BenchmarkEnvironmentWidget.h"
#include "core/MySqlHistoryWorker.h"

#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QThread>
#include <QEventLoop>
#include <QTimer>
#include <QLineEdit>
#include <QDialog>
#include <QAbstractItemView>
#include <QQuickItem>
#include <QSGRendererInterface>
#include <QFileInfo>
#include <QDir>
#include <QImage>
#include <QFont>
#include <QScreen>
#include <cmath>
#include <QLibrary>
#ifdef Q_OS_WIN
#include <windows.h>
#include "ui/WorkspaceActivation.h"
#endif

#include <functional>
#include <iostream>
#include "NvidiaCacheIntegrationProbe.h"
#include "RecordingSelectionIntegrationProbe.h"
#include "AnalysisWorkflowIntegrationProbe.h"

bool waitFor(const std::function<bool()>& predicate,int timeoutMs=4000)
{
    QElapsedTimer timer;
    timer.start();
    while(!predicate() && timer.elapsed()<timeoutMs) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    return predicate();
}

void settle(int ms) { QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); }

int main(int argc,char** argv)
{
    qputenv("QSG_RENDER_LOOP", "threaded");
#ifdef Q_OS_WIN
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
    QApplication app(argc,argv);
    std::cout<<std::unitbuf;
    QTemporaryDir temporary;
    QuickWorkspaceWindow workspace(temporary.filePath("history"));
    MainWindow& window = *workspace.businessController();
    workspace.show(); workspace.navigate(1);
    const auto analysisProbe=qEnvironmentVariable("FRAME_LAB_ANALYSIS_WORKFLOW_PROBE");
    if(!analysisProbe.isEmpty()) {
        const int result=analysisWorkflowIntegrationProbe(workspace,analysisProbe);
        workspace.quitApplication();settle(500);return result;
    }
    const auto recordingProbe=qEnvironmentVariable("FRAME_LAB_RECORDING_SELECTION_PROBE");
    if(!recordingProbe.isEmpty()) {
        const int result=recordingSelectionIntegrationProbe(workspace,recordingProbe);
        workspace.quitApplication();settle(500);return result;
    }
    const auto nvTarget=qEnvironmentVariable("FRAME_LAB_NVAPP_TARGET");
    if(!nvTarget.isEmpty()) {
        const auto captures=qEnvironmentVariable("FRAME_LAB_NVAPP_CAPTURE_DIR");
        const int result=nvidiaCacheIntegrationProbe(workspace,nvTarget,captures);
        workspace.quitApplication();settle(500);return result;
    }

    int failures=0;
    auto check=[&](bool condition,const char* name) {
        std::cout<<(condition?"PASS ":"FAIL ")<<name<<'\n';
        if(!condition)++failures;
    };
    auto* mode=window.findChild<QComboBox*>("sourceModeCombo");
    auto* value=window.findChild<QLabel*>("averageFpsValueLabel");
    auto* start=window.findChild<QPushButton*>("startBenchmarkButton");
    auto* hint=window.findChild<QLabel*>("captureHintLabel");

    // 正式目标没有开发宏：内部仍限定真实采集，但不给用户展示技术选择和路径。
    check(mode && mode->count()==1 && mode->currentData().toInt()==1
          && mode->currentText().contains("PresentMon") && mode->isHidden(),"production internally permits only real capture and hides selector");
    check(start && !start->isEnabled(),"benchmark waits for a real captured frame");
    check(hint && hint->text().contains("报告会标注采集来源"),"production explains capture boundary");
    std::function<QQuickItem*(QQuickItem*, const QString&)> visual = [&](QQuickItem* item, const QString& name) -> QQuickItem* {
        if (!item) return nullptr;
        if (item->objectName() == name) return item;
        for (auto* child : item->childItems()) if (auto* found = visual(child, name)) return found;
        return nullptr;
    };
    auto* source = visual(workspace.rootObject(), "quick_sourceModeCombo");
    auto* path = visual(workspace.rootObject(), "quick_presentMonPathEdit");
    auto* process = visual(workspace.rootObject(), "quick_processNameEdit");
    check(workspace.status() == QQuickView::Ready && source && !source->isVisible()
        && path && !path->isVisible() && process && !process->isVisible(),
        "production Quick hides advanced process input by default");
#ifdef Q_OS_WIN
    // 通过实际创建的文字项验收，不仅检查全局开关，防止 QML 覆盖后失效。
    auto* introduction=visual(workspace.rootObject(),"quickTestIntroduction");
    const QFont introductionFont=introduction ? introduction->property("font").value<QFont>() : QFont();
    auto luminance=[](const QColor& color) {
        auto linear=[](double component){return component<=.04045 ? component/12.92 : std::pow((component+.055)/1.055,2.4);};
        return .2126*linear(color.redF())+.7152*linear(color.greenF())+.0722*linear(color.blueF());
    };
    const auto ink=introduction ? introduction->property("color").value<QColor>() : QColor(Qt::white);
    check(introduction && introduction->property("renderType").toInt()==1
          && introductionFont.family()=="Microsoft YaHei UI" && introductionFont.pixelSize()>=13,
          "production Chinese body text uses native rendering and readable UI font");
    check(1.05/(luminance(ink)+.05)>=4.5,"production helper text contrast meets 4.5 against white");
    std::cout<<"TEXT display DPR="<<workspace.devicePixelRatio()<<" font="<<introductionFont.family().toStdString()
             <<" pixels="<<introductionFont.pixelSize()<<" contrast="<<1.05/(luminance(ink)+.05)<<'\n';
#endif
    auto* nativePath = window.findChild<QLineEdit*>("presentMonPathEdit");
    check(nativePath && nativePath->isHidden() && QFileInfo(nativePath->text()).isFile()
        && window.findChild<QPushButton*>("browsePresentMonButton")->isHidden(),
        "capture component resolves automatically without a browse control");
    check(hint && !hint->text().contains("PresentMon"), "normal help explains capture in user language");
    auto* worker=window.findChild<MySqlHistoryWorker*>();
    check(worker && waitFor([&]{return worker->isLocalReady();})
          && QFileInfo(temporary.filePath("history/frame-lab.sqlite")).isFile()
          && !worker->isConnected(),
          "production creates local history automatically without a remote database login");
    auto* bridge=qobject_cast<QuickBusinessBridge*>(workspace.rootObject()->property("businessBridge").value<QObject*>());
    auto* environment=window.findChild<BenchmarkEnvironmentWidget*>();
    check(bridge && environment,"player configuration bridge is ready");
    for(const auto* name:{"loadJsonButton","exportJsonButton","databaseSettingsButton","importGameRulesButton"}) {
        auto* native=window.findChild<QPushButton*>(name);
        check((!native || native->isHidden()) && !visual(workspace.rootObject(),QString("quick_")+name),
              "production has no format import or database setup control");
        check(bridge && !bridge->click(name) && !bridge->data().contains(name),
              "technical actions cannot be invoked through the player bridge");
    }
    if(environment && bridge) {
        auto fixture=environment->snapshot();
        fixture.savedGameSettings={{"MSAA","4×"},{"来源文件","private-config.ini"},
            {"读取时间","2026-10-19T00:00:00Z"},{"识别规则","internal-id"},{"规则库版本","1"}};
        environment->setSession(fixture);bridge->refresh();
        const auto config=bridge->data().value("gameConfiguration").toMap();
        const auto details=config.value("details").toList();
        check(details.size()==1 && details.first().toMap().value("label")=="MSAA"
              && !config.contains("source") && !config.contains("rules"),
              "player details show graphics settings without source files or rule identifiers");
        check(environment->snapshot().savedGameSettings==fixture.savedGameSettings,
              "simplified presentation preserves internal history provenance");
    }
    // 用正式入口验证分页和自适应：只改变呈现，配置快照和共同操作保持可用。
    auto* testPage=visual(workspace.rootObject(),"workspaceGameTestContent");
    auto* overview=visual(workspace.rootObject(),"quickTestOverview");
    auto* liveColumn=visual(workspace.rootObject(),"quickTestLiveColumn");
    auto* sessionCard=visual(workspace.rootObject(),"quickTestSessionCard");
    auto* hardwarePage=visual(workspace.rootObject(),"quickTestHardwarePage");
    auto* configurationPage=visual(workspace.rootObject(),"quickTestConfigurationPage");
    check(testPage && overview && hardwarePage && configurationPage
          && overview->isVisible() && !hardwarePage->isVisible() && !configurationPage->isVisible(),
          "performance opens on a focused overview instead of a long mixed page");
    check(waitFor([&]{return overview && overview->property("columns").toInt()==2
          && liveColumn->mapToScene(QPointF()).x()<sessionCard->mapToScene(QPointF()).x();}),
          "wide performance overview places live chart beside session progress");
    workspace.resize(1080,800);
    check(waitFor([&]{return overview && overview->property("columns").toInt()==1
          && sessionCard->mapToScene(QPointF()).y()>=liveColumn->mapToScene(QPointF(0,liveColumn->height())).y();}),
          "narrow performance overview stacks without squeezing live values");
    workspace.resize(1280,840);
    for(int tab:{1,2,0}) {
        auto* button=visual(workspace.rootObject(),QString("quickTestTab_%1").arg(tab));
        check(button && QMetaObject::invokeMethod(button,"clicked"),"performance tab uses its actual button action");
        check(waitFor([&]{return testPage->property("currentTab").toInt()==tab
              && overview->isVisible()==(tab==0) && hardwarePage->isVisible()==(tab==1)
              && configurationPage->isVisible()==(tab==2);}),"performance pages switch content exclusively");
        check(visual(workspace.rootObject(),"quickTestControlCard")->isVisible(),"test controls stay available on every performance tab");
    }
    check(visual(workspace.rootObject(),"quickTestHistory")
          && !visual(workspace.rootObject(),"quick_historyBrowseButton")
          && !visual(workspace.rootObject(),"quick_historyCompareButton"),
          "performance keeps one history entry with comparison inside history");
    const QString layoutCaptures=qEnvironmentVariable("FRAME_LAB_TEST_LAYOUT_CAPTURE_DIR");
    if(!layoutCaptures.isEmpty()) {
        for(int tab=0;tab<3;++tab) {
            testPage->setProperty("currentTab",tab); settle(250);
            check(workspace.grabWindow().save(QDir(layoutCaptures).filePath(QString("performance-tab-%1-light.png").arg(tab))),"production performance page captured");
        }
        workspace.resize(1080,800); testPage->setProperty("currentTab",0); settle(250);
        check(workspace.grabWindow().save(QDir(layoutCaptures).filePath("performance-overview-narrow.png")),"narrow performance overview captured");
        workspace.resize(1280,840);
        workspace.preferences()->setDarkMode(true); settle(350);
        const auto darkImage=workspace.grabWindow();
        check(darkImage.save(QDir(layoutCaptures).filePath("performance-overview-dark.png")),"dark performance overview captured");
        auto* history=visual(workspace.rootObject(),"quickTestHistory");
        auto* surface=history ? history->findChild<QObject*>("actionButtonSurface") : nullptr;
        auto* text=history ? history->property("contentItem").value<QQuickItem*>() : nullptr;
        const auto surfaceColor=surface ? surface->property("color").value<QColor>() : QColor(Qt::white);
        const auto textColor=text ? text->property("color").value<QColor>() : QColor(Qt::white);
        check(surface && text && (luminance(textColor)+.05)/(luminance(surfaceColor)+.05)>=4.5,
              "dark action text maintains 4.5 contrast against the actual button surface");
        const auto point=history->mapToScene(QPointF(14,14))*workspace.devicePixelRatio();
        const auto pixel=darkImage.pixelColor(qRound(point.x()),qRound(point.y()));
        check(pixel.lightnessF()<.3 && qAbs(pixel.lightnessF()-surfaceColor.lightnessF())<.1,
              "rendered dark button pixels no longer retain the light gradient");
        workspace.preferences()->setDarkMode(false); testPage->setProperty("currentTab",0); settle(150);
    }
    auto* target = window.findChild<QLineEdit*>("processNameEdit");
    target->clear(); window.findChild<QPushButton*>("startCaptureButton")->click();
    check(hint->text().contains("请先填写目标游戏")
        && !window.findChild<QPushButton*>("stopCaptureButton")->isEnabled(),
        "empty target is handled locally without starting capture");
    QElapsedTimer idle; idle.start();
    waitFor([&]{return idle.elapsed()>=700;},1000);
    check(value && value->text()==QStringLiteral("—"),"production does not generate simulated frames");

    // ScrollView 替换滚动条后仍须保留视口几何，不能缩成左上角的小圆点。
    for(int pageIndex:{1,2}) {
        workspace.navigate(pageIndex);
        auto* page=visual(workspace.rootObject(),pageIndex==1?"workspaceGameTestContent":"workspaceOverlayContent");
        QQuickItem* bar=nullptr;
        if(page)for(auto* child:page->childItems())
            if(child->inherits("QQuickScrollBar") && child->property("orientation").toInt()==Qt::Vertical){bar=child;break;}
        const auto correct=[&]{return page && bar && bar->parentItem()==page
            && qAbs(bar->x()-(page->width()-bar->width()))<1
            && qAbs(bar->y()-page->property("topPadding").toReal())<1
            && qAbs(bar->height()-page->property("availableHeight").toReal())<1;};
        check(waitFor(correct),pageIndex==1?"performance scrollbar follows viewport at right edge":"monitoring scrollbar follows viewport at right edge");
        workspace.resize(1080,780);
        check(waitFor(correct),"page scrollbar stays aligned after window resize");
        workspace.resize(1280,840);
        if(page && bar && bar->property("size").toReal()<1) {
            auto* content=page->property("contentItem").value<QQuickItem*>();
            bar->setProperty("position",(1-bar->property("size").toReal())*.5);
            check(waitFor([&]{return content && content->property("contentY").toReal()>0;}),
                "page scrollbar moves the actual scroll content");
            bar->setProperty("position",0);
            check(waitFor([&]{return content && qAbs(content->property("contentY").toReal())<1;}),
                "page scrollbar returns content to the top");
        }
    }
    workspace.navigate(4);
    check(waitFor([&]{return visual(workspace.rootObject(),"workspaceSettingsContent")->isVisible();}),"Settings has its own navigation page");
    auto* preferences=workspace.preferences();
    check(preferences && !preferences->autoStartAvailable() && !preferences->autoStart(),"isolated test cannot modify real startup registration");
    check(preferences->recordingShortcut()=="Ctrl+Shift+F9" && preferences->recordingCountdown()==3 && preferences->recordingSounds(),
          "new installation has a documented recording key and three-second audible countdown");
    preferences->setRecordingShortcut("Ctrl+Alt+F8");preferences->setRecordingCountdown(5);preferences->setRecordingSounds(false);
    preferences->setDarkMode(true); preferences->setAccentColor(QColor("#4c89d8")); preferences->setCloseToTray(true);
    {
        AppSettings reopened(temporary.filePath("history"));
        check(reopened.darkMode() && reopened.closeToTray() && qAbs(reopened.accentColor().hslHueF()-QColor("#4c89d8").hslHueF())<.01,
              "appearance and close behavior persist across settings instances");
        check(reopened.recordingShortcut()=="Ctrl+Alt+F8" && reopened.recordingCountdown()==5 && !reopened.recordingSounds(),
              "recording key countdown and sound choice persist across application settings instances");
    }
    check(waitFor([&]{auto* dark=visual(workspace.rootObject(),"quickDarkMode"); auto* tray=visual(workspace.rootObject(),"quickCloseToTray"); return dark && tray && dark->property("checked").toBool() && tray->property("checked").toBool();}),
          "visible dark/tray switches follow persisted preference changes");
    check(waitFor([&]{return workspace.rootObject()->findChild<QObject*>("quickWorkspaceSurface")->property("color").value<QColor>().lightnessF()<.25;}),
          "dark mode updates the actual workspace surface");
    const QString settingsCaptures=qEnvironmentVariable("FRAME_LAB_SETTINGS_CAPTURE_DIR");
    if(!settingsCaptures.isEmpty()) {
        waitFor([&]{return workspace.isVisible();});
        settle(450);
        check(workspace.grabWindow().save(QDir(settingsCaptures).filePath("settings-dark-blue.png")),"dark Settings captured");
        workspace.navigate(0); settle(450);
        check(workspace.grabWindow().save(QDir(settingsCaptures).filePath("home-dark-blue.png")),"dark Home captured");
        workspace.navigate(2); auto* monitor=visual(workspace.rootObject(),"workspaceOverlayContent"); monitor->setProperty("currentTab",1);
        settle(450);
        check(workspace.grabWindow().save(QDir(settingsCaptures).filePath("overlay-dark-blue.png")),"dark overlay editor captured");
        monitor->setProperty("currentTab",0);
    }
    if(QSystemTrayIcon::isSystemTrayAvailable()) {
        workspace.close();
        check(!workspace.isVisible(),"close-to-tray hides workspace without completing shutdown");
#ifdef Q_OS_WIN
        PostMessageW(reinterpret_cast<HWND>(workspace.winId()),FrameLab::workspaceRestoreMessage(QCoreApplication::applicationDirPath()),0,0);
#else
        workspace.restoreFromTray();
#endif
        check(waitFor([&]{return workspace.isVisible();}),"tray Open restores the same workspace");
    }
    preferences->setCloseToTray(false); preferences->setDarkMode(false); preferences->setAccentColor(QColor("#916acb"));
    workspace.navigate(4); QApplication::processEvents();
    if(!settingsCaptures.isEmpty()) { settle(450); workspace.grabWindow().save(QDir(settingsCaptures).filePath("settings-light.png")); }
    workspace.navigate(1);

#ifdef Q_OS_WIN
    QLibrary dwm(QStringLiteral("dwmapi"));
    using GetDwmAttribute = HRESULT (WINAPI*)(HWND, DWORD, PVOID, DWORD);
    if(auto get = reinterpret_cast<GetDwmAttribute>(dwm.resolve("DwmGetWindowAttribute"))) {
        DWORD corner = 0;
        const HRESULT status = get(reinterpret_cast<HWND>(workspace.winId()),33,&corner,sizeof(corner));
        if(SUCCEEDED(status)) check(corner==2,"production native window requests standard rounded corners");
        else std::cout<<"SKIP corner preference unavailable on this Windows version\n";
    }
#endif
    // 可选生产构建截图；只在视觉验收时读回 GPU，不参与动画性能计时。
    const QString captures=qEnvironmentVariable("FRAME_LAB_SHELL_CAPTURE_DIR");
    if(!captures.isEmpty()) {
        auto settle=[&](int duration=400) {
            QElapsedTimer timer;timer.start();
            waitFor([&]{return timer.elapsed()>=duration;},duration+1000);
        };
        auto capture=[&](const QString& name) {
            check(workspace.grabWindow().save(QDir(captures).filePath(name)),"production shell visual evidence saved");
        };
        workspace.navigate(0);settle();capture("production-home-expanded.png");
        auto* toggle=visual(workspace.rootObject(),"quickSidebarToggle");
        if(toggle) QMetaObject::invokeMethod(toggle,"triggered");
        settle();capture("production-home-collapsed.png");
        if(toggle) QMetaObject::invokeMethod(toggle,"triggered");
        settle();capture("production-titlebar.png");
        workspace.navigate(1);settle();capture("production-test.png");
        workspace.navigate(2);settle();capture("production-monitoring.png");
        workspace.resize(1080,780);settle();capture("production-monitoring-narrow.png");
    }

    // 从生产页面的真实入口打开编辑器，验证单 GPU 选择和原有快照路径。
    workspace.navigate(1);
    auto* gpu=window.findChild<QComboBox*>("environmentGpuCombo");
    window.findChild<QPushButton*>("detectHardwareButton")->click();
    auto* environmentDialog=window.findChild<QDialog*>("environmentDialog");
    window.findChild<QPushButton*>("editEnvironmentButton")->click();
    check(waitFor([&]{return environmentDialog->isVisible();}) && gpu && !gpu->isEditable(),
        "production environment entry opens a single-GPU dropdown");
    check(waitFor([&]{return environmentDialog->property("secondaryPolished").toBool();}),
        "environment GPU evidence waits for the production dialog theme");
    const auto gpuCaptures=qEnvironmentVariable("FRAME_LAB_GPU_CAPTURE_DIR");
    auto gpuCapture=[&](const QString& name,QWidget* widget) {
        if(gpuCaptures.isEmpty())return;
        check(widget->grab().save(QDir(gpuCaptures).filePath(name)),"GPU selection visual evidence saved");
    };
    gpuCapture("gpu-environment-default.png",environmentDialog);
    if(!gpuCaptures.isEmpty()) {
        gpu->showPopup(); waitFor([&]{return gpu->view()->isVisible();});
        gpuCapture("gpu-environment-options.png",gpu->view()->window()); gpu->hidePopup();
    }
    const auto beforeGpu=environment->snapshot();
    if(gpu->count()>1) {
        gpu->setCurrentIndex(1);
        check(environment->snapshot().gpuName==gpu->itemData(1).toString()
            && beforeGpu.gpuName!=environment->snapshot().gpuName,
            "production dropdown switches the next snapshot without changing the frozen environment");
        gpuCapture("gpu-environment-alternative.png",environmentDialog);
        gpu->setCurrentIndex(0);
    }
    preferences->setDarkMode(true); QApplication::processEvents();
    check(environmentDialog->styleSheet().contains(preferences->themeColor("#f5f3f9",false,true,preferences->accentColor()).name()),
          "open native environment dialog follows dark theme without reopening");
    if(!settingsCaptures.isEmpty()) { settle(220); environmentDialog->grab().save(QDir(settingsCaptures).filePath("environment-dark.png")); }
    preferences->setDarkMode(false); QApplication::processEvents();
    environmentDialog->resize(500,environmentDialog->height()); QApplication::processEvents();
    check(gpu->width()>120 && gpu->geometry().right()<=gpu->parentWidget()->width(),
        "GPU dropdown remains within the narrow environment editor");
    gpuCapture("gpu-environment-narrow.png",environmentDialog);
    environmentDialog->hide();
    preferences->setCloseToTray(true);
    bool shutdownReady=false;
    QObject::connect(&window,&MainWindow::workspaceCloseReady,[&]{shutdownReady=true;});
    workspace.quitApplication();
    check(waitFor([&]{return shutdownReady && !workspace.isVisible();}),"explicit Quit completes shutdown even with tray mode enabled");
    preferences->setCloseToTray(false);
    return failures?1:0;
}
