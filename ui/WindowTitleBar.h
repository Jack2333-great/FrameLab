#pragma once
#include <QWidget>
class QLabel;
class QPushButton;

// 标题栏只管理窗口操作，不负责采集、记录或数据库。
class WindowTitleBar : public QWidget
{
    Q_OBJECT
public:
    explicit WindowTitleBar(QWidget* window);
signals:
    void sidebarToggleRequested();
    void pageRequested(int page);
    void historyRequested();
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
private:
    QWidget* owner;
    QLabel* title;
    QPushButton* maximize;
    void toggleMaximized();
};
