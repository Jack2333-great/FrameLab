#include "QuickHomePage.h"
#include "TextRendering.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QDebug>
#include <QPlainTextEdit>
#include <QPropertyAnimation>
#include <QQuickItem>
#include <QQuickView>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariant>
#include <QEasingCurve>

QuickHomePage::QuickHomePage(QWidget* parent, bool dataOnly) : QWidget(parent), homeSnapshot(this)
{
    FrameLab::configureTextRendering();
    setObjectName("homePage");
    // 统一场景由顶层窗口直接绘制主页。本对象此时只保留快照和业务信号，
    // 不创建另一个 Quick 子窗或矩形背景，也不再有两层尺寸提交时序。
    if (dataOnly) {
        homeSnapshot.startHardwareProbe();
        return;
    }
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // 双层外壳由普通 QWidget 承载轻量地板，GPU 星图独立在上层内容面中呈现。
    // 旧原生容器曾贴到主窗口边缘；现在内容面有固定留白且独立缓动，不能占用拉伸命中区。
#ifdef Q_OS_WIN
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
    // 保留旧合成方式作诊断回退；正式路径不让 Quick 的离屏纹理拖慢整窗地板。
    if (qEnvironmentVariableIsSet("FRAME_LAB_QUICK_WIDGET_AB")) {
        widget = new QQuickWidget(this);
        widget->setResizeMode(QQuickWidget::SizeRootObjectToView);
        widget->setClearColor(QColor("#ffffff"));
        widget->setFocusPolicy(Qt::StrongFocus);
        widget->setObjectName("homeQuickWidgetAB");
        widget->setSource(QUrl("qrc:/ui/qml/HomeScene.qml"));
        if (widget->status() == QQuickWidget::Error)
            for (const auto& error : widget->errors()) qWarning() << "QuickHomePage QML:" << error;
        layout->addWidget(widget);
    } else {
        view = new QQuickView;
        view->setResizeMode(QQuickView::SizeRootObjectToView);
        view->setColor(QColor("#ffffff"));
        view->setSource(QUrl("qrc:/ui/qml/HomeScene.qml"));
        if (view->status() == QQuickView::Error)
            for (const auto& error : view->errors()) qWarning() << "QuickHomePage QML:" << error;
        auto* container = QWidget::createWindowContainer(view, this);
        container->setAttribute(Qt::WA_DontCreateNativeAncestors);
        container->setObjectName("homeQuickContainer");
        container->setFocusPolicy(Qt::StrongFocus);
        layout->addWidget(container);
    }
    if (QQuickItem* root = sceneRoot()) {
        root->setProperty("embeddedMode", true);
        root->setProperty("homeSnapshot", QVariant::fromValue(static_cast<QObject*>(&homeSnapshot)));
        root->setProperty("homeActions", QVariant::fromValue(static_cast<QObject*>(this)));
        entryAnimation = new QPropertyAnimation(root, "opacity", this);
        entryAnimation->setDuration(320);
        entryAnimation->setEasingCurve(QEasingCurve::OutCubic);
    }
    // 实际硬件探测与旧主页一样异步执行；窗口尺寸变化只重排场景，不跑 CIM。
    homeSnapshot.startHardwareProbe();
}

void QuickHomePage::playEntryTransition()
{
    if (!entryAnimation || !sceneRoot()) return;
    // 淡入留在场景内部；原生 Quick 与诊断用 QQuickWidget 使用同一动画。
    entryAnimation->stop();
    entryAnimation->setStartValue(0.35);
    entryAnimation->setEndValue(1.0);
    entryAnimation->start();
}

QQuickItem* QuickHomePage::sceneRoot() const
{
    return widget ? widget->rootObject() : (view ? view->rootObject() : nullptr);
}

void QuickHomePage::setHardware(const QString& cpuName, const QString& gpuName)
{
    homeSnapshot.setHardware(cpuName, gpuName);
}

void QuickHomePage::setHistory(const std::vector<BenchmarkSession>& sessions)
{
    homeSnapshot.setHistory(sessions);
}


void QuickHomePage::showHardwareDetails()
{
    // 正式统一场景内打开详情面板，不重新创建 Widgets 文本窗口。
    if (receivers(SIGNAL(hardwareDetailsRequested())) > 0) {
        emit hardwareDetailsRequested();
        return;
    }
    auto* dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("hardwareDetailsDialog");
    dialog->setWindowTitle("这台电脑 · 硬件详情");
    dialog->resize(740, 660);
    auto* layout = new QVBoxLayout(dialog);
    auto* text = new QPlainTextEdit(dialog);
    text->setReadOnly(true);
    const auto rows = homeSnapshot.hardwareRows();
    const QString gpu = rows.size() > 1 ? rows[1].toMap().value("value").toString() : QString();
    const QString monitors = rows.size() > 4 ? rows[4].toMap().value("value").toString() : QString();
    text->setPlainText((homeSnapshot.hardwareDetails().isEmpty()
        ? QString("硬件信息正在后台探测，稍后重新打开即可。") : homeSnapshot.hardwareDetails())
        + "\n\n显卡（DXGI 专用显存，可能小于标称容量）\n" + gpu
        + "\n\n当前活动显示器\n" + monitors);
    layout->addWidget(text);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    connect(close, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    layout->addWidget(close);
    dialog->show();
}
