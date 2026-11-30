#include "mainwindow.h"
#include "core/benchmarkanalyzer.h"
#include "core/MySqlHistoryRepository.h"
#include <QApplication>
#include <QTemporaryDir>
#include <QPushButton>
#include <QLineEdit>
#include <QDialog>
#include <QLabel>
#include <QTableWidget>
#include <QTimer>
#include <QElapsedTimer>
#include <QThread>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QFile>
#include <iostream>
#include <functional>

// 用实际界面点击验证迁移/记录/对比/离线，所有数据库写入限定验证表。
int main(int argc, char** argv)
{
    QApplication app(argc,argv);
    app.setApplicationName("QtRealtimePerformanceMonitor");
    MySqlConnectionSettings settings;
    if (!MySqlConnectionSettings::loadProtected(settings)) return 1;
    // GUI 保存连接设置也隔离到 Qt 测试配置目录，不覆盖用户原配置。
    QStandardPaths::setTestModeEnabled(true);
    app.setApplicationName("FrameLabMySqlGuiTest");
    std::cout << std::unitbuf;
    int failures = 0;
    auto check = [&](bool ok,const char* name) { std::cout << (ok ? "PASS " : "FAIL ") << name << '\n'; if (!ok) ++failures; };
    auto wait = [&](int ms) { QElapsedTimer t; t.start(); while(t.elapsed()<ms) { app.processEvents(); QThread::msleep(5); } };
    auto waitFor = [&](const std::function<bool()>& predicate) {
        QElapsedTimer t; t.start();
        while(!predicate() && t.elapsed()<8000) { app.processEvents(); QThread::msleep(5); }
        return predicate();
    };
    auto control = QSqlDatabase::addDatabase("QMYSQL","gui-validation-control");
    control.setHostName(settings.host); control.setPort(settings.port); control.setDatabaseName("frame_lab");
    if (!control.open(settings.user,settings.password)) return 1;
    auto exec = [&](const QString& sql) { QSqlQuery q(control); return q.exec(sql); };
    auto count = [&] { QSqlQuery q(control); return q.exec("SELECT COUNT(*) FROM frame_sessions_validation") && q.next() ? q.value(0).toInt() : -1; };
    check(exec("DELETE FROM frame_sessions_validation"),"isolated GUI validation table");
    QTemporaryDir temporary;
    BenchmarkHistoryStore local(temporary.filePath("history"));
    auto fixture = [&](int day,double time) {
        BenchmarkSession s;
        s.gameName="GUI 验证游戏"; s.resolution="1920x1080"; s.graphicsPreset="High";
        s.cpuName="CPU"; s.gpuName="GPU"; s.rayTracingPreset="Off";
        s.upscalingMethod="Off"; s.upscalingQualityMode="Off";
        s.testTime=QDateTime::fromString(QString("2026-09-%1T12:00:00.000Z").arg(day),Qt::ISODateWithMs);
        s.frames={{0,time},{1,time}}; s.result=BenchmarkAnalyzer().analyze(s.frames); return s;
    };
    const auto old = fixture(10,20), last = fixture(11,10);
    check(local.save(old),"local-only history fixture");
    {
        MySqlHistoryRepository remote(true);
        check(remote.open(settings) && remote.save(last),"remote-only history fixture");
    }
    {
        MainWindow window(nullptr,local.directory(),true);
        auto* worker=window.findChild<MySqlHistoryWorker*>("historyDatabaseWorker");
        quint64 latestRevision=0;
        QObject::connect(worker,&MySqlHistoryWorker::historyReady,&window,[&](quint64 revision,const BenchmarkSessionList&,const QStringList&) {latestRevision=revision;});
        auto button = [&](const char* name) { return window.findChild<QPushButton*>(name); };
        window.show(); wait(100);
        // 对话框是模态的，用定时器填写实际控件而不是直接调用私有业务函数。
        auto databaseAction = [&](bool correct,bool offline) {
            QTimer driver; driver.setInterval(25); bool handled=false;
            QElapsedTimer deadline; deadline.start();
            QObject::connect(&driver,&QTimer::timeout,&window,[&] {
                auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog || dialog->objectName()!="databaseSettingsDialog") return;
                if (deadline.elapsed()>8000) { check(false,"database dialog timeout"); dialog->reject(); return; }
                if (handled) {
                    if (!correct && !offline && dialog->findChild<QPushButton*>("connectDatabaseButton")->isEnabled()) {
                        check(dialog->isVisible() && button("databaseSettingsButton")->text().contains("MySQL"),"failed async change retains good connection");
                        dialog->findChild<QLineEdit*>("databasePasswordEdit")->clear();
                        check(dialog->grab().save("database-settings.png"),"redacted database dialog screenshot");
                        dialog->reject();
                    }
                    return;
                }
                handled=true;
                auto* password=dialog->findChild<QLineEdit*>("databasePasswordEdit");
                check(password && password->echoMode()==QLineEdit::Password && password->text().isEmpty(),"password field masked and not prefilled");
                if (offline) {
                    for (auto* b:dialog->findChildren<QPushButton*>()) if(b->text()=="本次仅使用本地 SQLite") b->click();
                    return;
                }
                dialog->findChild<QLineEdit*>("databaseHostEdit")->setText(settings.host);
                dialog->findChild<QLineEdit*>("databaseUserEdit")->setText(settings.user);
                password->setText(correct ? settings.password : "intentionally-wrong-test-password");
                dialog->findChild<QPushButton*>("connectDatabaseButton")->click();
            });
            driver.start(); button("databaseSettingsButton")->click(); driver.stop();
            check(handled,"database dialog exercised");
        };
        databaseAction(true,false);
        check(waitFor([&] { return button("databaseSettingsButton")->text().contains("MySQL") && count()==2; }),"actual GUI background connection migrates local history");
        databaseAction(false,false);
        window.findChild<QLineEdit*>("environmentGameEdit")->setText("GUI 验证游戏");
        button("startBenchmarkButton")->click(); wait(1300); button("stopBenchmarkButton")->click();
        check(waitFor([&] { return count()==3 && button("historyCompareButton")->isVisible(); }),"completed recording dual-saved and comparison shown");
        // 等数据库历史回调到达，再打开包含远程独有记录的对比。
        wait(100);
        // 对比中远程独有与本地/远程重复记录只计一次。
        QTimer comparisonDriver; comparisonDriver.setInterval(25); bool compared=false;
        QObject::connect(&comparisonDriver,&QTimer::timeout,&window,[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget()); if(!dialog) return;
            auto tables=dialog->findChildren<QTableWidget*>();
            for (auto* table:tables) if(table->columnCount()==6 && table->rowCount()>0) {
                check(table->item(0,2)->text().contains("75.00") && table->item(0,4)->text().contains("100.00"),"merged average and previous exclude duplicate history");
                compared=true;
            }
            dialog->accept();
        });
        comparisonDriver.start(); button("historyCompareButton")->click(); comparisonDriver.stop();
        check(compared,"comparison dialog database integration");
        check(window.grab().save("dashboard-mysql.png"),"connected dashboard screenshot");
        // 新游戏完成后，再投递旧游戏查询结果，验证版本号门禁防止错误对比出现。
        const quint64 oldRevision=latestRevision;
        window.findChild<QLineEdit*>("environmentGameEdit")->setText("另一个线程验证游戏");
        button("startBenchmarkButton")->click(); wait(1300); button("stopBenchmarkButton")->click();
        check(waitFor([&]{return latestRevision!=oldRevision;}),"new session receives its own history revision");
        bool staleReturned=false;
        auto staleConnection=QObject::connect(worker,&MySqlHistoryWorker::historyReady,&window,[&](quint64 revision,const BenchmarkSessionList& history,const QStringList&) {
            if(revision==oldRevision) staleReturned=!history.empty();
        });
        auto oldCurrent=old; oldCurrent.testTime=QDateTime::currentDateTime().addDays(1);
        worker->previous(oldCurrent,oldRevision);
        check(waitFor([&]{return staleReturned;}) && !button("historyCompareButton")->isVisible(),"late old-game result cannot overwrite current comparison");
        QObject::disconnect(staleConnection);
        databaseAction(false,true);
        const int before=count();
        // 模拟计时器每秒供帧，等待超过一个周期，不能用短固定延时碰运气。
        button("startBenchmarkButton")->click(); wait(1300); button("stopBenchmarkButton")->click();
        // 完整分析异步收尾；以真实导出就绪条件等待，不再假设点击停止后同步完成。
        check(waitFor([&]{return button("exportJsonButton")->isEnabled();}) && count()==before
              && button("databaseSettingsButton")->text().contains("SQLite"),"offline recording and export remain functional");
        // 关闭中有尚未执行的真实 SQL：行锁延迟保存，窗口等待但主线程心跳继续。
        databaseAction(true,false);
        check(waitFor([&] {return button("databaseSettingsButton")->text().contains("MySQL");}),"reconnected for shutdown test");
        check(control.transaction(),"GUI close row-lock transaction");
        { QSqlQuery lock(control); check(lock.exec("SELECT id FROM frame_sessions_validation FOR UPDATE"),"GUI close validation rows locked"); }
        button("startBenchmarkButton")->click(); wait(1300);
        int ticks=0; QTimer pulse; pulse.setInterval(10);
        QObject::connect(&pulse,&QTimer::timeout,&window,[&]{++ticks;}); pulse.start();
        QTimer::singleShot(400,&window,[&]{control.rollback();});
        window.close();
        check(window.isVisible(),"close waits for background save rather than terminating thread");
        check(waitFor([&]{return !window.isVisible();}) && ticks>15 && count()>=4,"closing live recording backs up and drains slow SQL while responsive");
    }
    check(exec("DELETE FROM frame_sessions_validation"),"GUI validation rows cleaned");
    QFile::remove(MySqlConnectionSettings::defaultPath());
    control.close(); control=QSqlDatabase(); QSqlDatabase::removeDatabase("gui-validation-control");
    return failures ? 1 : 0;
}
