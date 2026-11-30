#include "ui/QuickHomePage.h"

#include <QApplication>
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickView>
#include <QWheelEvent>
#include <QDir>
#include <QImage>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QThread>

#include <iostream>

// Repeater 产生的项目属于视觉树，不一定成为根项目的 QObject 子对象。
QQuickItem* findVisual(QQuickItem* root, const QString& name)
{
    if (!root) return nullptr;
    if (root->objectName() == name) return root;
    for (QQuickItem* child : root->childItems())
        if (QQuickItem* match = findVisual(child, name)) return match;
    return nullptr;
}

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QTemporaryDir fixture;
    QDir().mkpath(fixture.path() + "/game-artwork/v1");
    QImage poster(600, 900, QImage::Format_RGB32);
    poster.fill(QColor("#7755aa"));
    if (!poster.save(fixture.path() + "/game-artwork/v1/730-600x900.jpg")) return 1;
    QuickHomeSnapshot isolated(nullptr, fixture.path());
    BenchmarkSession sample;
    sample.gameName = "Counter-Strike 2";
    sample.dataSource = BenchmarkDataSource::PresentMon;
    isolated.setHistory({sample});
    QuickHomePage page;
    page.resize(1000, 800);
    page.show();
    QApplication::processEvents();
    QQuickWidget* widget = page.quickWidget();
    QQuickView* view = page.quickView();
    const bool ready = page.sceneRoot() && ((widget && widget->status() == QQuickWidget::Ready)
                                          || (view && view->status() == QQuickView::Ready));
    if (!ready && widget) for (const auto& error : widget->errors())
        std::cout << "QML_ERROR " << error.toString().toStdString() << '\n';
    std::cout << (ready ? "PASS" : "FAIL") << " QML root loaded\n";
    if (!ready) return 1;
    const bool controls = page.sceneRoot()->findChild<QQuickItem*>("homeStartTestButton")
        && page.sceneRoot()->findChild<QQuickItem*>("homeFirstTestButton")
        && page.sceneRoot()->findChild<QQuickItem*>("homeBrowseHistoryButton")
        && page.sceneRoot()->findChild<QQuickItem*>("homeHardwareDetailsButton");
    std::cout << (controls ? "PASS" : "FAIL") << " homepage controls loaded\n";
    const bool rows = findVisual(page.sceneRoot(), "homeHardwareRow0")
        && findVisual(page.sceneRoot(), "homeHardwareRow6");
    std::cout << (rows ? "PASS" : "FAIL") << " hardware rows loaded\n";
    page.sceneRoot()->setProperty("homeSnapshot", QVariant::fromValue(static_cast<QObject*>(&isolated)));
    QElapsedTimer artworkWait; artworkWait.start();
    QQuickItem* cover = nullptr;
    while (artworkWait.elapsed() < 3000) {
        QApplication::processEvents();
        cover = findVisual(page.sceneRoot(), "homeGameCover0");
        if (cover && cover->property("status").toInt() == 1) break;
        QThread::msleep(5);
    }
    const bool artwork = cover && cover->property("status").toInt() == 1
        && cover->property("sourceSize").toSize() == QSize(300,450)
        && cover->parentItem()->width() == 64 && cover->parentItem()->height() == 96;
    std::cout << (artwork ? "PASS" : "FAIL") << " HD poster loaded at full aspect ratio with DPI sampling\n";
    // 缩小主页后用真实滚轮事件滚到底，确认末项存储信息能完整进入可见区域。
    page.resize(850, 650);
    QApplication::processEvents();
    auto* viewport = findVisual(page.sceneRoot(), "homeHardwareViewport");
    auto* storage = findVisual(page.sceneRoot(), "homeHardwareRow6");
    bool reachable = viewport && storage;
    if (reachable) {
        const QPointF point = viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() / 2));
        const QPoint global = widget ? widget->mapToGlobal(point.toPoint()) : view->mapToGlobal(point.toPoint());
        QWheelEvent wheel(point, global, QPoint(), QPoint(0, -12000),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(widget ? static_cast<QObject*>(widget) : static_cast<QObject*>(view), &wheel);
        QApplication::processEvents();
        const QRectF storageBounds = storage->mapRectToItem(viewport, storage->boundingRect());
        reachable = viewport->property("contentY").toReal() > 0
            && viewport->boundingRect().adjusted(0, -1, 0, 1).contains(storageBounds);
    }
    std::cout << (reachable ? "PASS" : "FAIL") << " narrow hardware card wheel reaches storage row\n";
    return controls && rows && reachable && artwork ? 0 : 1;
}
