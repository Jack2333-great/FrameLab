#include "ui/BenchmarkHistoryDialog.h"
#include "mainwindow.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/benchmarkanalyzer.h"
#include "core/BenchmarkProtocol.h"
#include "core/SqliteHistoryRepository.h"
#include <QApplication>
#include <QTemporaryDir>
#include <QTableWidget>
#include <QPushButton>
#include <QLineEdit>
#include <QComboBox>
#include <QLabel>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <QFile>
#include <QDir>
#include <functional>
#include <iostream>

// 使用独立临时目录和真实控件；不写用户历史，不连接生产数据库。
bool until(const std::function<bool()>& predicate)
{
    QElapsedTimer clock; clock.start();
    while (!predicate() && clock.elapsed()<8000) { QApplication::processEvents(); QThread::msleep(3); }
    return predicate();
}
int main(int argc,char** argv)
{
    QApplication app(argc,argv);
    std::cout<<std::unitbuf;
    int failures=0;
    auto check=[&](bool ok,const char* name) { std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n'; if (!ok) ++failures; };
    QTemporaryDir temporary;
    const auto path=temporary.filePath("history");
    BenchmarkHistoryStore store(path);
    BenchmarkSession s;
    s.dataSource=BenchmarkDataSource::DevelopmentSimulation;
    s.formatVersion=BenchmarkFormat::CurrentSchemaVersion;
    s.clientVersion=BenchmarkFormat::ClientVersion;
    s.analyzerVersion=BenchmarkFormat::AnalyzerVersion;
    BenchmarkProtocol::stampCurrent(s);
    s.gameName="Alpha"; s.resolution="1920x1080"; s.graphicsPreset="High";
    s.cpuName="CPU"; s.gpuName="GPU"; s.upscalingMethod="Off"; s.upscalingQualityMode="Off"; s.rayTracingPreset="Off";
    s.frames={{0,20},{1,20}}; s.result=BenchmarkAnalyzer().analyze(s.frames);
    s.testTime=QDateTime::fromString("2026-09-01T12:00:00.000Z",Qt::ISODateWithMs);
    for (int i=0;i<25;++i) {
        auto fixture=s; fixture.testTime=s.testTime.addSecs(i); fixture.gameName=i==24?"Beta":"Alpha";
        check(store.save(fixture),"create isolated fixture");
    }
    const auto files=QDir(path).entryList({"*.json"},QDir::Files);
    QFile::copy(QDir(path).filePath(files.first()),QDir(path).filePath("duplicate.json"));
    QFile bad(QDir(path).filePath("bad.json")); check(bad.open(QIODevice::WriteOnly),"create corrupt fixture"); bad.write("broken"); bad.close();
    MySqlHistoryWorker worker(true);
    {
        BenchmarkHistoryDialog dialog(worker,path); dialog.show();
        auto* table=dialog.findChild<QTableWidget*>("historyRecordsTable");
        auto* filter=dialog.findChild<QLineEdit*>("historyGameFilter");
        auto* refresh=dialog.findChild<QPushButton*>("historyRefreshButton");
        auto* load=dialog.findChild<QPushButton*>("historyLoadButton");
        auto* next=dialog.findChild<QPushButton*>("historyNextPage");
        check(!load->isEnabled(),"loading has no selectable stale record");
        filter->setText("alpha"); // 返回时必须使用最新筛选，而不是请求时的条件。
        check(until([&]{return refresh->isEnabled();}) && table->rowCount()==20,"filter while background request is pending");
        check(table->columnCount()==8 && table->item(0,3)->text().contains("不可打榜")
              && table->item(0,4)->text().toInt()>0,"history shows trust state and score");
        check(dialog.findChild<QLabel*>("historyStatusLabel")->text().contains("25") &&
              !dialog.findChild<QLabel*>("historyStatusLabel")->toolTip().isEmpty(),"dedup and corrupt record warning");
        table->selectRow(0); check(load->isEnabled(),"selection enables load");
        next->click(); check(table->rowCount()==4 && !load->isEnabled(),"pagination clears stale selection");
        filter->setText("not-found"); check(table->rowCount()==0 && !load->isEnabled(),"no matching game");
        filter->clear(); check(table->rowCount()==20 && table->item(0,0)->text()=="Beta","newest first across games");
        QApplication::processEvents();
        dialog.grab().save(QApplication::applicationDirPath()+"/history-browser-preview.png");
        dialog.findChild<QComboBox*>("historySortOrder")->setCurrentIndex(1);
        check(table->item(0,1)->text()==s.testTime.toLocalTime().toString("yyyy-MM-dd HH:mm:ss"),"oldest first");
        table->selectRow(0); load->click();
        check(dialog.result()==QDialog::Accepted && BenchmarkHistoryStore::fingerprint(dialog.selectedSession())==BenchmarkHistoryStore::fingerprint(s),"loads complete selected snapshot");
    }
    {
        BenchmarkHistoryDialog empty(worker,temporary.filePath("empty"));
        auto* refresh=empty.findChild<QPushButton*>("historyRefreshButton");
        check(until([&]{return refresh->isEnabled();}) && empty.findChild<QTableWidget*>()->rowCount()==0,"empty directory");
        refresh->click(); empty.reject(); // 销毁仍在读取的窗口，迟到信号不能访问悬空对象。
    }
    {
        // 正式 SQLite 入口只显示摘要；完整帧在选择后异步读取。
        MySqlHistoryWorker local(true,nullptr,temporary.filePath("paged.sqlite"),path);
        BenchmarkHistoryDialog dialog(local,path);dialog.show();
        auto* table=dialog.findChild<QTableWidget*>("historyRecordsTable");
        auto* refresh=dialog.findChild<QPushButton*>("historyRefreshButton");
        auto* filter=dialog.findChild<QLineEdit*>("historyGameFilter");
        check(until([&]{return refresh->isEnabled();})&&table->rowCount()==20,"SQL first page after migration");
        dialog.findChild<QPushButton*>("historyNextPage")->click();
        check(until([&]{return refresh->isEnabled();})&&table->rowCount()==5,"SQL second page does not reset to first");
        filter->setText("missing");filter->setText("Alpha");
        check(until([&]{return refresh->isEnabled();})&&table->rowCount()==20&&table->item(0,0)->text()=="Alpha","latest SQL filter wins");
        dialog.findChild<QComboBox*>("historySortOrder")->setCurrentIndex(1);
        check(until([&]{return refresh->isEnabled();})&&table->item(0,1)->text()==s.testTime.toLocalTime().toString("yyyy-MM-dd HH:mm:ss"),"SQL oldest ordering");
        table->selectRow(0);dialog.findChild<QPushButton*>("historyLoadButton")->click();
        check(until([&]{return dialog.result()==QDialog::Accepted;})&&dialog.selectedSession().frames.size()==2
            &&BenchmarkHistoryStore::fingerprint(dialog.selectedSession())==BenchmarkHistoryStore::fingerprint(s),"SQL lazy load returns validated full frames");
        local.shutdown();check(until([&]{return local.isStopped();}),"SQL lazy load shutdown drains CPU tasks");
    }
    {
        const auto database=temporary.filePath("large.sqlite");
        {
            SqliteHistoryRepository repository;check(repository.open(database),"large isolated SQL history");
            for(int i=0;i<205;++i){auto record=s;record.testTime=s.testTime.addSecs(i);check(repository.save(record),"seed beyond former browse budget");}
        }
        MySqlHistoryWorker local(true,nullptr,database);
        BenchmarkHistoryDialog dialog(local,{});
        auto* refresh=dialog.findChild<QPushButton*>("historyRefreshButton");
        auto* table=dialog.findChild<QTableWidget*>("historyRecordsTable");
        check(until([&]{return refresh->isEnabled();}),"large SQL ready");
        for(int i=0;i<10;++i){dialog.findChild<QPushButton*>("historyNextPage")->click();check(until([&]{return refresh->isEnabled();}),"large SQL next page");}
        check(table->rowCount()==5&&dialog.findChild<QLabel*>("historyPageLabel")->text().contains("205"),"all records beyond 200 remain accessible");
        // 摘要展示后被删除的记录，不能通过旧选择重新加载。
        const auto id=BenchmarkHistoryStore::fingerprint(s);
        bool removed=false;QObject::connect(&local,&MySqlHistoryWorker::trashChanged,&app,[&](bool ok,const QString&){removed=ok;});
        local.setTrashed(id,true);check(until([&]{return removed;}),"trash selected oldest record");
        table->selectRow(4);dialog.findChild<QPushButton*>("historyLoadButton")->click();
        check(until([&]{return refresh->isEnabled();})&&dialog.result()!=QDialog::Accepted
            &&dialog.findChild<QLabel*>("historyStatusLabel")->text().contains("删除"),"stale selection rejects deleted payload");
        // 销毁请求中的窗口，Qt 自动断开回调，后台仍可正常排空。
        auto* late=new BenchmarkHistoryDialog(local,{});delete late;
        local.shutdown();check(until([&]{return local.isStopped();}),"closed SQL dialog cannot receive late callback");
    }
    {
        MainWindow window(nullptr,path); window.show();
        bool selected=false;
        QTimer driver;
        QObject::connect(&driver,&QTimer::timeout,&app,[&] {
            auto* dialog=window.findChild<BenchmarkHistoryDialog*>();
            if (!dialog) return;
            if (!dialog->findChild<QPushButton*>("historyRefreshButton")->isEnabled()) return;
            auto* table=dialog->findChild<QTableWidget*>();
            if (!table->rowCount()) { dialog->reject(); return; }
            table->selectRow(0); selected=true; dialog->findChild<QPushButton*>("historyLoadButton")->click();
        });
        driver.start(20);
        // 防止回归失败使模态窗口永久等待。
        QTimer::singleShot(10000,&window,[&] { if(auto* d=window.findChild<BenchmarkHistoryDialog*>()) d->reject(); });
        window.findChild<QPushButton*>("historyBrowseButton")->click(); driver.stop();
        check(selected && window.findChild<QPushButton*>("exportCsvButton")->isEnabled()
            && window.findChild<QLabel*>("resultP99Value")
            && window.findChild<QLabel*>("resultP99Value")->text().endsWith(" ms"),
            "main window loads selected history without file picker");
        window.findChild<QPushButton*>("startBenchmarkButton")->click();
        check(!window.findChild<QPushButton*>("historyBrowseButton")->isEnabled(),"recording prevents replacing current session");
        window.findChild<QPushButton*>("stopBenchmarkButton")->click();
        window.close(); until([&]{return !window.isVisible();});
    }
    worker.shutdown(); check(until([&]{return worker.isStopped();}),"safe shutdown after browser closes");
    return failures?1:0;
}
