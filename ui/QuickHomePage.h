#pragma once

#include <QWidget>

#include "QuickHomeSnapshot.h"

class QQuickView;
class QQuickWidget;
class QQuickItem;
class QPropertyAnimation;

/* 正式主页的 Qt Quick 显示容器。
 * MainWindow 仍负责提供数据和处理导航；此类不直接管理数据库或测试过程。
 */
class QuickHomePage : public QWidget
{
    Q_OBJECT
public:
    explicit QuickHomePage(QWidget* parent = nullptr, bool dataOnly = false);
    void setHardware(const QString& cpuName, const QString& gpuName);
    void setHistory(const std::vector<BenchmarkSession>& sessions);
    QuickHomeSnapshot* snapshot() { return &homeSnapshot; }
    QQuickView* quickView() const { return view; }
    QQuickWidget* quickWidget() const { return widget; }
    QQuickItem* sceneRoot() const;
    void playEntryTransition();

    // QML 按钮只发出意图，业务入口仍由 MainWindow 按原有路径处理。
    Q_INVOKABLE void startTest() { emit startTestRequested(); }
    Q_INVOKABLE void refresh() { emit refreshRequested(); }
    Q_INVOKABLE void browseHistory() { emit browseHistoryRequested(); }
    Q_INVOKABLE void showHardwareDetails();

signals:
    void hardwareDetailsRequested();
    void startTestRequested();
    void refreshRequested();
    void browseHistoryRequested();

private:
    QuickHomeSnapshot homeSnapshot;
    QQuickView* view = nullptr;
    QQuickWidget* widget = nullptr;
    QPropertyAnimation* entryAnimation = nullptr;
};
