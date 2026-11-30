#include "BenchmarkComparisonDialog.h"
#include "core/BenchmarkSessionComparator.h"
#include <QVBoxLayout>
#include <QLabel>
#include <QTableWidget>
#include <QHeaderView>
#include <QDialogButtonBox>
#include <QPushButton>

namespace {
QTableWidget* table(int rows, const QStringList& headers, const char* name, QWidget* parent)
{
    auto* widget = new QTableWidget(rows, headers.size(), parent);
    widget->setObjectName(name);
    widget->setHorizontalHeaderLabels(headers);
    widget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    widget->verticalHeader()->hide();
    widget->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    // 表格保持紧凑；过长配置可悬停查看全文，避免一条 GPU 名撑高所有行。
    widget->setWordWrap(false);
    widget->verticalHeader()->setDefaultSectionSize(34);
    return widget;
}
void cell(QTableWidget* table, int row, int column, const QString& text, bool changed = false)
{
    auto* item = new QTableWidgetItem(text);
    item->setToolTip(text);
    if (changed) {
        item->setBackground(QColor("#fff0d9"));
        item->setForeground(QColor("#815321"));
        auto font = item->font(); font.setBold(true); item->setFont(font);
    }
    table->setItem(row, column, item);
}
}

BenchmarkComparisonDialog::BenchmarkComparisonDialog(const BenchmarkSession& current,
        const std::vector<BenchmarkSession>& history, QWidget* parent) : QDialog(parent)
{
    setObjectName("historyComparisonDialog");
    setWindowTitle("同游戏历史对比");
    resize(1040, 760);
    auto* layout = new QVBoxLayout(this);
    const auto comparison = BenchmarkSessionComparator::compare(current, history);
    auto* title = new QLabel(this);
    title->setObjectName("historyComparisonTitle");
    title->setTextFormat(Qt::PlainText);
    title->setWordWrap(true);
    title->setText(QString("%1 · 历史 %2 次 · %3\n当前：%4　上一次：%5")
        .arg(current.gameName).arg(comparison.count)
        .arg(comparison.mixedConfiguration ? "混合配置平均" : "历史配置一致")
        .arg(current.testTime.toString("yyyy-MM-dd HH:mm:ss.zzz"), comparison.previousTime.toString("yyyy-MM-dd HH:mm:ss.zzz")));
    layout->addWidget(title);
    auto* explanation = new QLabel("每次历史测试等权取平均，不包含当前和未来记录。变化列为“差值 / 百分比”；绿色改善、红色下降。黄色配置表示变化，仅展示关联，不推断硬件优劣。", this);
    explanation->setWordWrap(true);
    layout->addWidget(explanation);
    auto* metrics = table(comparison.metrics.size(), {"指标", "当前", "历史平均", "相对平均变化", "上一次", "相对上次变化"}, "historyMetricsTable", this);
    layout->addWidget(metrics, 1);
    int row = 0;
    for (const auto& m : comparison.metrics) {
        cell(metrics, row, 0, m.name);
        cell(metrics, row, 1, QString::number(m.current, 'f', 2));
        cell(metrics, row, 2, QString::number(m.average, 'f', 2));
        cell(metrics, row, 4, QString::number(m.previous, 'f', 2));
        auto change = [&](int column, double baseline) {
            const auto percentage = BenchmarkMetricComparison::percent(m.current, baseline);
            const double difference = m.current - baseline;
            cell(metrics, row, column, QString::number(difference, 'f', 2) + " / "
                 + (percentage ? QString::number(*percentage, 'f', 1) + "%" : "无法计算"));
            if (difference != 0) metrics->item(row, column)->setForeground(
                QColor((m.higherIsBetter ? difference > 0 : difference < 0) ? "#216b51" : "#ab453b"));
        };
        change(3, m.average); change(5, m.previous);
        ++row;
    }
    auto* settings = table(comparison.configurations.size(), {"配置", "当前", "历史配置（全部取值）", "上一次"}, "historyConfigTable", this);
    layout->addWidget(settings, 1);
    row = 0;
    for (const auto& config : comparison.configurations) {
        cell(settings, row, 0, config.name);
        cell(settings, row, 1, config.current, config.changedFromHistory || config.changedFromPrevious);
        cell(settings, row, 2, config.historical.join(" / "), config.changedFromHistory);
        cell(settings, row, 3, config.previous, config.changedFromPrevious);
        ++row;
    }
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close, this);
    close->button(QDialogButtonBox::Close)->setText("关闭");
    connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(close);
}
