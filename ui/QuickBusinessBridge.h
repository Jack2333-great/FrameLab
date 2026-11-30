#pragma once

#include <QObject>
#include <QVariantMap>
#include <QPointer>
#include <QTimer>
#include <QVector>

class MainWindow;
class QWidget;
class QWindow;

/* 页面适配器只传递值和用户操作，不复制业务算法，也不把旧页面画成位图。
 * 隐藏控件暂时承接已有信号/槽；可见页面完全由同一个 Quick 场景绘制。
 */
class QuickBusinessBridge : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap data READ data NOTIFY dataChanged)
    Q_PROPERTY(QVariantList metrics READ metrics NOTIFY metricsChanged)
public:
    explicit QuickBusinessBridge(MainWindow* controller, QObject* parent = nullptr);
    QVariantMap data() const { return snapshot; }
    QVariantList metrics() const { return snapshot.value("metrics").toList(); }
    void setActivePage(int page);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool click(const QString& name);
    Q_INVOKABLE bool edit(const QString& name, const QVariant& value);
    Q_INVOKABLE void selectMetric(int row);
    Q_INVOKABLE void checkMetric(int row, bool checked);
    Q_INVOKABLE void checkMetrics(const QStringList& ids, bool checked);
    Q_INVOKABLE bool setOverlayColor(const QString& controlName, const QString& color);
    Q_INVOKABLE void applyOverlayStyle(int index);
    Q_INVOKABLE QVariantMap beginOverlayPreview();
    Q_INVOKABLE void endOverlayPreview();
    Q_INVOKABLE void saveOverlayPosition(int x, int y, int width, int height, int areaWidth, int areaHeight);
    void setWorkspaceWindow(QWindow* window) { workspaceWindow = window; }
    Q_INVOKABLE bool moveMetric(int from, int to);
signals:
    void dataChanged();
    void metricsChanged();
private:
    QWidget* control(const QString& name) const;
    QPointer<MainWindow> controller;
    QVariantMap snapshot;
    QTimer sampleTimer;
    int activePage = 0;
    QVector<QPointer<QWidget>> sampledControls;
    QWindow* workspaceWindow = nullptr;
};
