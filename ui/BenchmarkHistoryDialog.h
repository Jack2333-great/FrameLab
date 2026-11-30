#pragma once
#include "core/MySqlHistoryWorker.h"
#include <QDialog>

class QLineEdit;
class QComboBox;
class QTableWidget;
class QLabel;
class QPushButton;

/* 历史浏览窗口：正式入口后台读取摘要页，选中后才加载完整快照。
 * 不打开文件选择器，不修改历史，也不把历史帧混进实时曲线。
 */
class BenchmarkHistoryDialog : public QDialog
{
    Q_OBJECT
public:
    BenchmarkHistoryDialog(MySqlHistoryWorker& worker,
                           const QString& directory,
                           QWidget* parent=nullptr);
    const BenchmarkSession& selectedSession() const { return selected; }
private:
    MySqlHistoryWorker& worker;
    QString directory;
    BenchmarkSessionList records;
    std::vector<size_t> filtered;
    BenchmarkSession selected;
    QLineEdit* filter;
    QComboBox* order;
    QTableWidget* table;
    QLabel* status;
    QLabel* pageLabel;
    QPushButton* refresh;
    QPushButton* load;
    QPushButton* previous;
    QPushButton* next;
    quint64 request=0;
    int page=0;
    static constexpr int pageSize=20;
    bool busy=false;
    BenchmarkHistoryPage summaryPage;
    quint64 loadRequest=0;
    void requestPage();
    void reload();
    void applyFilter();
    void renderPage();
    void loadSelected();
};
