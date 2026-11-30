#include "WindowTitleBar.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QPainter>
#include <QMouseEvent>
#include <QWindow>
#include <QMenu>
#include <QMessageBox>

namespace {
// 工具栏使用矢量图形，不依赖系统字体是否包含侧栏符号。
class WorkspaceToolButton : public QPushButton
{
public:
    explicit WorkspaceToolButton(QWidget* parent) : QPushButton(parent) {}
protected:
    void paintEvent(QPaintEvent* event) override
    {
        QPushButton::paintEvent(event);
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(isEnabled() ? QColor("#756b80") : QColor("#c6bfcd"), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        const QRectF box(width() / 2.0 - 9, height() / 2.0 - 8, 18, 16);
        p.drawRoundedRect(box, 4, 4);
        p.drawLine(QPointF(box.left() + 6, box.top() + 1), QPointF(box.left() + 6, box.bottom() - 1));
    }
};
// 使用矢量线条绘制窗口图标，避免字体中的方框/关闭符号显示不一致。
class CaptionButton : public QPushButton
{
public:
    enum Kind { Minimize, Maximize, Close };
    CaptionButton(Kind kind, QWidget* window, QWidget* parent) : QPushButton(parent), kind(kind), owner(window)
    { setFixedSize(46, 36); setCursor(Qt::ArrowCursor); }
protected:
    void paintEvent(QPaintEvent* event) override
    {
        QPushButton::paintEvent(event);
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#655c70"), 1.4));
        const QRectF box(width()/2.0-5, height()/2.0-5, 10, 10);
        if (kind == Minimize) p.drawLine(box.bottomLeft(), box.bottomRight());
        else if (kind == Close) { p.drawLine(box.topLeft(), box.bottomRight()); p.drawLine(box.topRight(), box.bottomLeft()); }
        else if (!owner->isMaximized()) p.drawRect(box);
        else { p.drawRect(box.translated(2,-2)); p.fillRect(box, QColor("#f5f3f7")); p.drawRect(box); }
    }
private:
    Kind kind;
    QWidget* owner;
};
}

WindowTitleBar::WindowTitleBar(QWidget* window) : QWidget(window), owner(window)
{
    setObjectName("windowTitleBar");
    setAttribute(Qt::WA_StyledBackground);
    setFixedHeight(44);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(18, 4, 6, 4); layout->setSpacing(6);
    auto toolbarButton = [this](const char* name, const QString& hint) {
        auto* button = new WorkspaceToolButton(this);
        button->setObjectName(name);
        button->setFixedSize(36, 32);
        button->setToolTip(hint); button->setAccessibleName(hint);
        return button;
    };
    auto* sidebarToggle = toolbarButton("workspaceSidebarButton", "显示或隐藏侧栏");
    layout->addWidget(sidebarToggle);
    connect(sidebarToggle, &QPushButton::clicked, this, &WindowTitleBar::sidebarToggleRequested);
    auto menuButton = [this, layout](const QString& label, const char* name) {
        auto* button = new QPushButton(label, this);
        button->setObjectName(name);
        button->setFixedSize(48, 32);
        auto* menu = new QMenu(button);
        button->setMenu(menu);
        layout->addWidget(button);
        return menu;
    };
    auto* fileMenu = menuButton("文件", "workspaceFileMenuButton");
    connect(fileMenu->addAction("浏览本机历史…"), &QAction::triggered, this, &WindowTitleBar::historyRequested);
    connect(fileMenu->addAction("退出"), &QAction::triggered, owner, &QWidget::close);
    auto* viewMenu = menuButton("视图", "workspaceViewMenuButton");
    const QStringList pages{"主页", "性能测试", "游戏监测"};
    for (int i = 0; i < pages.size(); ++i)
        connect(viewMenu->addAction(pages[i]), &QAction::triggered, this, [this, i] { emit pageRequested(i); });
    auto* helpMenu = menuButton("帮助", "workspaceHelpMenuButton");
    connect(helpMenu->addAction("关于 Frame Lab"), &QAction::triggered, this, [this] {
        QMessageBox::information(owner, "Frame Lab", "游戏性能分析工作台\n本机测试、历史对比与实时悬浮监控。");
    });
    layout->addSpacing(12);
    auto* mark = new QLabel(this); mark->setObjectName("titleBarMark");
    mark->setFixedSize(26, 26);
    mark->setPixmap(owner->windowIcon().pixmap(QSize(24, 24)));
    mark->setAccessibleName("Frame Lab 图标");
    title = new QLabel(owner->windowTitle(), this); title->setTextFormat(Qt::PlainText);
    title->setObjectName("titleBarText");
    // 文字区域不吞掉鼠标，拖动和双击由标题栏统一处理。
    mark->setAttribute(Qt::WA_TransparentForMouseEvents);
    title->setAttribute(Qt::WA_TransparentForMouseEvents);
    layout->addWidget(mark); layout->addWidget(title); layout->addStretch();
    auto* minimize = new CaptionButton(CaptionButton::Minimize, owner, this);
    maximize = new CaptionButton(CaptionButton::Maximize, owner, this);
    auto* close = new CaptionButton(CaptionButton::Close, owner, this);
    minimize->setObjectName("windowMinimizeButton"); maximize->setObjectName("windowMaximizeButton"); close->setObjectName("windowCloseButton");
    minimize->setToolTip("最小化"); minimize->setAccessibleName("最小化");
    close->setToolTip("关闭"); close->setAccessibleName("关闭");
    layout->addWidget(minimize); layout->addWidget(maximize); layout->addWidget(close);
    connect(minimize, &QPushButton::clicked, owner, &QWidget::showMinimized);
    connect(maximize, &QPushButton::clicked, this, &WindowTitleBar::toggleMaximized);
    // 使用 close()，确保走 MainWindow 现有 closeEvent 采集清理，不直接退出进程。
    connect(close, &QPushButton::clicked, owner, &QWidget::close);
    owner->installEventFilter(this);
    maximize->setToolTip("最大化"); maximize->setAccessibleName("最大化");
}

void WindowTitleBar::toggleMaximized()
{
    if (owner->isMaximized()) owner->showNormal(); else owner->showMaximized();
}
bool WindowTitleBar::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == owner && event->type() == QEvent::WindowStateChange) {
        const QString text = owner->isMaximized() ? "还原" : "最大化";
        maximize->setToolTip(text); maximize->setAccessibleName(text); maximize->update();
    } else if (watched == owner && event->type() == QEvent::WindowTitleChange) title->setText(owner->windowTitle());
    return QWidget::eventFilter(watched, event);
}
void WindowTitleBar::mousePressEvent(QMouseEvent* event)
{
    // 请求操作系统移动窗口，保留拖到屏幕边缘的系统贴靠行为。
    if (event->button() == Qt::LeftButton && owner->windowHandle()) owner->windowHandle()->startSystemMove();
    QWidget::mousePressEvent(event);
}
void WindowTitleBar::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) { toggleMaximized(); event->accept(); }
    else QWidget::mouseDoubleClickEvent(event);
}
