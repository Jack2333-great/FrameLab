#pragma once

#include "OverlayTypes.h"

#include <QWidget>

/* 无边框、置顶、默认鼠标穿透的外置游戏信息悬浮窗。 */
class PerformanceOverlayWindow : public QWidget
{
    Q_OBJECT
public:
    explicit PerformanceOverlayWindow(QWidget* parent = nullptr);
    void setOverlaySettings(const OverlaySettings& settings);
    void setDisplayItems(const QVector<OverlayDisplayItem>& items);
    void setEditMode(bool enabled);
    bool isEditMode() const { return editing; }
    bool isDragging() const { return dragging; }
    QSize contentSize() const;

signals:
    void dragDeltaRequested(const QPoint& delta);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    OverlaySettings currentSettings;
    QVector<OverlayDisplayItem> displayItems;
    bool editing = false;
    bool dragging = false;
    QPoint dragStartGlobal;
    QPoint dragStartPosition;
    QPoint accumulatedDrag;
    void applyNativeWindowStyle();
};
