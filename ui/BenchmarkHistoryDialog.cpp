#include "BenchmarkHistoryDialog.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QFile>
#include <QColor>
#include <algorithm>
#include "core/BenchmarkProtocol.h"

BenchmarkHistoryDialog::BenchmarkHistoryDialog(MySqlHistoryWorker& service,
                                               const QString& path,
                                               QWidget* parent)
    : QDialog(parent), worker(service), directory(path)
{
    setObjectName("benchmarkHistoryDialog");
    setWindowTitle("测试历史 · FRAME / LAB");
    QFile style(":/ui/dashboard.qss");
    const auto theme=style.open(QIODevice::ReadOnly)?QString::fromUtf8(style.readAll()):QString();
    setStyleSheet(theme);
    resize(1180,620);
    setMinimumSize(780,460);
    auto* layout=new QVBoxLayout(this);
    layout->setContentsMargins(20,20,20,20); layout->setSpacing(14);
    auto* heading=new QLabel("测试历史",this);
    auto font=heading->font(); font.setPointSize(17); font.setBold(true); heading->setFont(font);
    layout->addWidget(heading);
    auto* controls=new QHBoxLayout;
    filter=new QLineEdit(this); filter->setObjectName("historyGameFilter");
    filter->setPlaceholderText("按游戏名称筛选…"); filter->setClearButtonEnabled(true);
    order=new QComboBox(this); order->setObjectName("historySortOrder");
    order->addItems({"时间：最新优先","时间：最早优先"});
    refresh=new QPushButton("刷新",this); refresh->setObjectName("historyRefreshButton");
    controls->addWidget(filter,1); controls->addWidget(order); controls->addWidget(refresh);
    layout->addLayout(controls);
    status=new QLabel(this); status->setObjectName("historyStatusLabel");
    status->setWordWrap(true); status->setTextFormat(Qt::PlainText); layout->addWidget(status);
    table=new QTableWidget(0,8,this); table->setObjectName("historyRecordsTable");
    table->setHorizontalHeaderLabels({"游戏","测试时间","配置","来源 / 信任","分数","平均 FPS","1% Low","帧数"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setWordWrap(false); table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(38);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(2,QHeaderView::Stretch);
    layout->addWidget(table,1);
    auto* footer=new QHBoxLayout;
    previous=new QPushButton("上一页",this); previous->setObjectName("historyPreviousPage");
    next=new QPushButton("下一页",this); next->setObjectName("historyNextPage");
    pageLabel=new QLabel(this); pageLabel->setObjectName("historyPageLabel");
    load=new QPushButton("加载所选测试",this); load->setObjectName("historyLoadButton");
    load->setProperty("primary",true); load->setEnabled(false);
    auto* cancel=new QPushButton("关闭",this);
    footer->addWidget(previous); footer->addWidget(pageLabel); footer->addWidget(next);
    footer->addStretch(); footer->addWidget(cancel); footer->addWidget(load); layout->addLayout(footer);
    connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
    connect(refresh,&QPushButton::clicked,this,&BenchmarkHistoryDialog::reload);
    connect(filter,&QLineEdit::textChanged,this,&BenchmarkHistoryDialog::applyFilter);
    connect(order,&QComboBox::currentIndexChanged,this,&BenchmarkHistoryDialog::applyFilter);
    connect(previous,&QPushButton::clicked,this,[this] { --page; if(worker.usesLocalStorage())requestPage();else renderPage(); });
    connect(next,&QPushButton::clicked,this,[this] { ++page; if(worker.usesLocalStorage())requestPage();else renderPage(); });
    connect(table,&QTableWidget::itemSelectionChanged,this,[this] {
        load->setEnabled(!busy && table->currentRow()>=0 && !table->selectedItems().isEmpty());
    });
    connect(load,&QPushButton::clicked,this,&BenchmarkHistoryDialog::loadSelected);
    connect(table,&QTableWidget::cellDoubleClicked,this,[this](int,int) { loadSelected(); });
    connect(&worker,&MySqlHistoryWorker::pageReady,this,[this](quint64 id,const BenchmarkHistoryPage& result){
        if(!worker.usesLocalStorage()||id!=request)return;
        summaryPage=result;page=result.page;busy=false;refresh->setEnabled(true);
        status->setText(QString("本地历史 · 共 %1 条匹配测试%2").arg(result.total)
            .arg(result.warnings.isEmpty()?QString():QStringLiteral(" · 读取提示（悬停查看）")));
        status->setToolTip(result.warnings.join('\n'));renderPage();
    });
    connect(&worker,&MySqlHistoryWorker::recordReady,this,[this](quint64 id,const BenchmarkSession& session,const QString& error){
        if(!loadRequest||id!=loadRequest)return;
        loadRequest=0;busy=false;refresh->setEnabled(true);
        if(!error.isEmpty()){status->setText(error);renderPage();return;}
        selected=session;accept();
    });
    connect(&worker,&MySqlHistoryWorker::browseReady,this,
        [this](quint64 id,const BenchmarkSessionList& sessions,const QStringList& warnings) {
            // 迟到结果不能覆盖新的刷新；对话框销毁时 Qt 自动断开此回调。
            if (id!=request) return;
            records=sessions; busy=false; refresh->setEnabled(true);
            status->setText((worker.isConnected()?QString("本地 + MySQL"):QString("本地历史 · 离线可用"))
                +QString(" · 共 %1 条测试").arg(records.size())
                +(warnings.isEmpty()?QString():QString(" · %1 项读取提示（悬停查看）").arg(warnings.size())));
            status->setToolTip(warnings.join('\n'));
            applyFilter();
        });
    reload();
}

void BenchmarkHistoryDialog::reload()
{
    if(worker.usesLocalStorage()){page=0;requestPage();return;}
    busy=true; records.clear(); applyFilter(); refresh->setEnabled(false);
    status->setText("正在后台读取历史记录…"); status->setToolTip({});
    request=worker.browse(directory);
    if (!request) { busy=false; status->setText("后台服务正在关闭，无法读取历史。"); }
}

void BenchmarkHistoryDialog::applyFilter()
{
    if(worker.usesLocalStorage()){page=0;requestPage();return;}
    // 过滤只改变索引，不移动 Session；翻页后不能误加载之前选中的行。
    filtered.clear();
    const auto keyword=filter->text().trimmed();
    for (size_t i=0;i<records.size();++i) {
        if (records[i].gameName.contains(keyword,Qt::CaseInsensitive)) filtered.push_back(i);
    }
    if (order->currentIndex()==1) std::reverse(filtered.begin(),filtered.end());
    page=0; renderPage();
}

void BenchmarkHistoryDialog::renderPage()
{
    table->clearSelection(); table->setCurrentCell(-1,-1); table->setRowCount(0); load->setEnabled(false);
    const bool summaries=worker.usesLocalStorage();
    const int count=summaries?summaryPage.total:static_cast<int>(filtered.size());
    const int pages=std::max(1,(count+pageSize-1)/pageSize);
    page=std::clamp(page,0,pages-1);
    const int first=summaries?0:page*pageSize;
    const int end=summaries?static_cast<int>(summaryPage.rows.size()):std::min(count,(page+1)*pageSize);
    for (int i=first;i<end;++i) {
        const auto& s=summaries?summaryPage.rows[i].session:records[filtered[i]];
        const auto config=s.resolution+" · "+s.graphicsPreset;
        const auto detail=config+"\nCPU: "+s.cpuName+"\nGPU: "+s.gpuName
            +"\nRT: "+(s.rayTracingKnown?(s.rayTracingEnabled?QString("开启"):QString("关闭")):QString("未知"))
            +" "+s.rayTracingPreset+"\n超分: "+s.upscalingMethod+" "+s.upscalingQualityMode;
        const QString trust=benchmarkTrustLabel(s.dataSource,s.importedRecord);
        // 正式摘要已保存指标；翻页不再在 GUI 排序整场原始帧。
        const int score=summaries?BenchmarkProtocol::calculateScore(s.result):BenchmarkProtocol::evaluate(s).score;
        const QStringList values={s.gameName,s.testTime.toLocalTime().toString("yyyy-MM-dd HH:mm:ss"),config,trust,
            s.scoreVersion>0?QString::number(score):QStringLiteral("—"),
            QString::number(s.result.averageFps,'f',2),QString::number(s.result.onePercentLowFps,'f',2),QString::number(summaries?s.result.frameCount:s.frames.size())};
        const int row=table->rowCount(); table->insertRow(row);
        for (int c=0;c<values.size();++c) {
            auto* item=new QTableWidgetItem(values[c]); item->setToolTip(c==2?detail:values[c]);
            if (c==3 && s.dataSource!=BenchmarkDataSource::PresentMon) item->setForeground(QColor("#9b6534"));
            table->setItem(row,c,item);
        }
    }
    pageLabel->setText(QString("%1 / %2 页 · %3 条%4").arg(page+1).arg(pages).arg(count)
        .arg(count==0?" · 暂无匹配记录":""));
    previous->setEnabled(!busy && page>0); next->setEnabled(!busy && page+1<pages);
}

void BenchmarkHistoryDialog::loadSelected()
{
    const int row=table->currentRow();
    if(worker.usesLocalStorage()){
        if(busy||row<0||table->selectedItems().isEmpty()||row>=static_cast<int>(summaryPage.rows.size()))return;
        busy=true;load->setEnabled(false);previous->setEnabled(false);next->setEnabled(false);refresh->setEnabled(false);
        status->setText("正在后台校验并加载所选记录…");
        loadRequest=worker.loadRecord(summaryPage.rows[row].id);
        if(!loadRequest){busy=false;status->setText("后台服务正在关闭。");}
        return;
    }
    const int index=page*pageSize+row;
    if (busy || row<0 || table->selectedItems().isEmpty() || index>=static_cast<int>(filtered.size())) return;
    // 返回读取时已严格验证的完整快照；文件随后被删除也不影响本次选择。
    selected=records[filtered[index]];
    accept();
}

void BenchmarkHistoryDialog::requestPage()
{
    // 初始化、快速筛选和翻页只保留最新请求，旧选择立即失效。
    const int requestedPage=page;
    loadRequest=0;busy=true;summaryPage={};renderPage();page=requestedPage;refresh->setEnabled(false);
    BenchmarkHistoryQuery query;query.game=filter->text().trimmed();query.page=page;
    query.oldestFirst=order->currentIndex()==1;
    status->setText("正在后台读取历史摘要…");request=worker.page(query);
    if(!request){busy=false;status->setText("后台服务正在关闭。");}
}
