#include "PerformanceOverlayWindow.h"

#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

PerformanceOverlayWindow::PerformanceOverlayWindow(QWidget* parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
    setObjectName("performanceOverlayWindow");
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    applyNativeWindowStyle();
    hide();
}

void PerformanceOverlayWindow::setOverlaySettings(const OverlaySettings& settings)
{
    currentSettings = settings;
    if (!dragging && size() != contentSize()) resize(contentSize());
    update();
}

void PerformanceOverlayWindow::setDisplayItems(const QVector<OverlayDisplayItem>& items)
{
    displayItems = items;
    if (!dragging && size() != contentSize()) resize(contentSize());
    update();
}

void PerformanceOverlayWindow::setEditMode(bool enabled)
{
    if (editing == enabled) return;
    dragging = false;
    editing = enabled;
    setCursor(enabled ? Qt::SizeAllCursor : Qt::ArrowCursor);
    applyNativeWindowStyle();
    update();
}

QSize PerformanceOverlayWindow::contentSize() const
{
    const qreal scale = currentSettings.scalePercent / 100.0;
    QFont font(currentSettings.fontFamily, qRound(currentSettings.fontSize * scale));
    font.setBold(currentSettings.bold);
    const QFontMetrics metrics(font);
    const int padding = qRound(currentSettings.padding * scale);
    const int spacing = qRound(currentSettings.spacing * scale);
    if (displayItems.isEmpty()) return QSize(220, metrics.height() + padding * 2);
    int columns = 1;
    if (currentSettings.layout == OverlayLayoutMode::Horizontal) columns = displayItems.size();
    else if (currentSettings.layout == OverlayLayoutMode::Grid)
        columns = qMin(currentSettings.gridColumns, displayItems.size());
    const int rows = (displayItems.size() + columns - 1) / columns;
    int cellWidth = 0;
    for (const auto& item : displayItems) {
        const QString text = QString("%1  %2%3").arg(item.label, item.value,
            item.unit.isEmpty() ? QString{} : " " + item.unit);
        cellWidth = qMax(cellWidth, metrics.horizontalAdvance(text));
    }
    return QSize(padding * 2 + columns * cellWidth + qMax(0, columns - 1) * spacing,
                 padding * 2 + rows * metrics.height() + qMax(0, rows - 1) * spacing);
}

void PerformanceOverlayWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal scale = currentSettings.scalePercent / 100.0;
    const int padding = qRound(currentSettings.padding * scale);
    const int spacing = qRound(currentSettings.spacing * scale);
    QColor background = currentSettings.backgroundColor;
    background.setAlphaF(currentSettings.backgroundOpacity / 100.0);
    QPainterPath backgroundPath;
    backgroundPath.addRoundedRect(rect().adjusted(1, 1, -1, -1),
                                  currentSettings.cornerRadius, currentSettings.cornerRadius);
    painter.fillPath(backgroundPath, background);
    if (editing || currentSettings.backgroundOpacity > 0) {
        painter.setPen(QPen(editing ? currentSettings.accentColor : QColor(255,255,255,35), editing ? 2 : 1));
        painter.drawPath(backgroundPath);
    }

    QFont font(currentSettings.fontFamily, qRound(currentSettings.fontSize * scale));
    font.setBold(currentSettings.bold);
    painter.setFont(font);
    QFontMetrics metrics(font);
    int columns = 1;
    if (currentSettings.layout == OverlayLayoutMode::Horizontal) columns = qMax(1, displayItems.size());
    else if (currentSettings.layout == OverlayLayoutMode::Grid)
        columns = qMax(1, qMin(currentSettings.gridColumns, displayItems.size()));
    const int cellWidth = columns > 0
        ? (width() - padding * 2 - qMax(0, columns - 1) * spacing) / columns : width();

    for (int index = 0; index < displayItems.size(); ++index) {
        const int row = index / columns;
        const int column = index % columns;
        const QRect cell(padding + column * (cellWidth + spacing),
                         padding + row * (metrics.height() + spacing), cellWidth, metrics.height());
        const OverlayDisplayItem& item = displayItems.at(index);
        const QString label = item.label + "  ";
        const QString value = item.value + (item.unit.isEmpty() ? QString{} : " " + item.unit);
        const int labelWidth = metrics.horizontalAdvance(label);
        if (currentSettings.textOutline) {
            painter.setPen(currentSettings.outlineColor);
            for (const QPoint offset : {QPoint(-1,0), QPoint(1,0), QPoint(0,-1), QPoint(0,1)}) {
                painter.drawText(cell.translated(offset), Qt::AlignLeft | Qt::AlignVCenter, label);
                painter.drawText(cell.adjusted(labelWidth,0,0,0).translated(offset), Qt::AlignLeft | Qt::AlignVCenter, value);
            }
        }
        painter.setPen(currentSettings.accentColor);
        painter.drawText(cell, Qt::AlignLeft | Qt::AlignVCenter, label);
        painter.setPen(item.available ? item.color : QColor(125, 140, 160));
        painter.drawText(cell.adjusted(labelWidth,0,0,0), Qt::AlignLeft | Qt::AlignVCenter, value);
    }
}

void PerformanceOverlayWindow::mousePressEvent(QMouseEvent* event)
{
    if (editing && event->button() == Qt::LeftButton) {
        // 拖动只使用固定起点，不把控制器/窗口系统产生的当前位置累积进鼠标位移。
        dragging = true; dragStartGlobal = event->globalPosition().toPoint();
        dragStartPosition = pos(); accumulatedDrag = {};
        event->accept(); return;
    }
    QWidget::mousePressEvent(event);
}

void PerformanceOverlayWindow::mouseMoveEvent(QMouseEvent* event)
{
    if (dragging) {
        const QPoint delta = event->globalPosition().toPoint() - dragStartGlobal;
        move(dragStartPosition + delta);
        accumulatedDrag = delta;
        event->accept(); return;
    }
    QWidget::mouseMoveEvent(event);
}

void PerformanceOverlayWindow::mouseReleaseEvent(QMouseEvent* event)
{
    if (dragging && event->button() == Qt::LeftButton) {
        dragging = false;
        emit dragDeltaRequested(pos() - dragStartPosition);
        event->accept(); return;
    }
    QWidget::mouseReleaseEvent(event);
}

void PerformanceOverlayWindow::applyNativeWindowStyle()
{
#ifdef Q_OS_WIN
    const HWND window = reinterpret_cast<HWND>(winId());
    LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    style |= WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (editing) style &= ~WS_EX_TRANSPARENT;
    else style |= WS_EX_TRANSPARENT;
    SetWindowLongPtrW(window, GWL_EXSTYLE, style);
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
#endif
}
