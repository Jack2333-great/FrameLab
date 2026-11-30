#pragma once

#include <QEvent>
#include <QPainter>
#include <QPointer>
#include <QRegion>
#include <QPixmap>
#include <QtMath>
#include <QWidget>

/*
 * CardShadowBackdrop
 *
 * 只绘制卡片外围的柔和阴影，不把整张卡片及其中的文字、图表
 * 先离屏渲染后再合成。卡片移动或调整大小时自动跟随。
 */
class CardShadowBackdrop : public QWidget
{
public:
    explicit CardShadowBackdrop(QWidget* card)
        : QWidget(card->parentWidget()), target(card)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setObjectName(QStringLiteral("cardShadowBackdrop"));
        // 阴影只画轮廓；让 Qt 先传播父控件背景，缩放露出的新区域不能保留旧像素。
        card->installEventFilter(this);
        syncGeometry();
        lower();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == target && (event->type() == QEvent::Move
            || event->type() == QEvent::Resize || event->type() == QEvent::Show
            || event->type() == QEvent::Hide)) {
            syncGeometry();
        }
        return QWidget::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        // 小卡片没有足够空间容纳四角，保持原始矢量路径，避免九宫格重叠。
        if (width() < 96 || height() < 96) {
            drawShadow(painter, rect());
            return;
        }
        const qreal dpr = devicePixelRatioF();
        if (shadowTile.isNull() || shadowTile.devicePixelRatio() != dpr) {
            shadowTile = QPixmap(qCeil(128 * dpr), qCeil(128 * dpr));
            shadowTile.setDevicePixelRatio(dpr);
            shadowTile.fill(Qt::transparent);
            QPainter tilePainter(&shadowTile);
            drawShadow(tilePainter, QRect(0, 0, 128, 128));
        }
        // 四角原尺寸拷贝，只有平直的边延展；绝不缩放整张卡片或文字。
        // 跨屏 DPI 改变时重新生成，不能沿用旧分辨率导致模糊。
        const qreal source[] = {0, 48, 80, 128};
        const qreal x[] = {0, 48, qreal(width() - 48), qreal(width())};
        const qreal y[] = {0, 48, qreal(height() - 48), qreal(height())};
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                if (row == 1 && column == 1) continue; // 中心完全透明。
                painter.drawPixmap(QRectF(x[column], y[row], x[column + 1] - x[column], y[row + 1] - y[row]),
                    shadowTile, QRectF(source[column] * dpr, source[row] * dpr,
                        (source[column + 1] - source[column]) * dpr,
                        (source[row + 1] - source[row]) * dpr));
            }
        }
    }

private:
    static void drawShadow(QPainter& painter, const QRect& bounds)
    {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(Qt::NoBrush);
        const QRectF cardRect = bounds.adjusted(18, 12, -18, -24).translated(0, 6);
        // 多层细线只覆盖边缘区域，近似原先 19–23 px 的紫色柔光阴影。
        for (int spread = 16; spread >= 2; spread -= 2) {
            painter.setPen(QPen(QColor(56, 36, 109, 4), 2));
            painter.drawRoundedRect(cardRect.adjusted(-spread, -spread, spread, spread),
                                    13 + spread, 13 + spread);
        }
    }
    void syncGeometry()
    {
        if (!target) return;
        const QRect box = target->geometry().adjusted(-18, -12, 18, 24);
        setGeometry(box);
        // 中央没有任何阴影像素，不必为它重复传播、绘制整张父控件背景。
        // 保留宽裕的圆角安全带，掩码只裁掉本来完全透明的内矩形，不改阴影外观。
        const QRect emptyCenter = rect().adjusted(18, 12, -18, -24)
            .translated(0, 6).adjusted(16, 16, -16, -16);
        const QRegion ring = QRegion(rect()).subtracted(QRegion(emptyCenter));
        if (mask() != ring) setMask(ring);
        setVisible(target->isVisible());
        lower();
    }

    QPointer<QWidget> target;
    QPixmap shadowTile;
};

inline void installCardShadow(QWidget* card)
{
    new CardShadowBackdrop(card);
}
