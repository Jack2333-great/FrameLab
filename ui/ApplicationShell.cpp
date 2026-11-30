#include "ApplicationShell.h"

#include <QButtonGroup>
#include <QEasingCurve>
#include <QEvent>
#include <QFrame>
#include <QResizeEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStackedWidget>
#include <QVariantAnimation>
#include <QVBoxLayout>

// 与原先的半透明浅紫遮罩像素等价，但直接填充颜色，不再把整页离屏渲染成纹理。
class PageTransitionVeil : public QWidget
{
public:
    explicit PageTransitionVeil(QWidget* parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        // 遮罩为半透明色，背景交给 Qt 传播；窗口变大时不可留下未初始化条带。
    }
    void setOpacity(qreal value) { opacity = value; update(); }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QColor shade("#f7f6fc");
        shade.setAlphaF(opacity);
        painter.fillRect(rect(), shade);
    }
private:
    qreal opacity = 0;
};

ApplicationShell::ApplicationShell(QWidget* homePage,
                                   QWidget* gameTestPage,
                                   QWidget* overlayPage,
                                   QWidget* parent)
    : QWidget(parent)
{
    setObjectName("applicationShell");
    setAttribute(Qt::WA_StyledBackground);

    sidebar = new QWidget(this);
    sidebar->setObjectName("applicationSidebar");
    sidebar->setFixedWidth(212);
    auto* navigation = new QVBoxLayout(sidebar);
    navigation->setContentsMargins(18, 26, 18, 20);
    navigation->setSpacing(5);

    auto* brand = new QLabel("Frame Lab", sidebar);
    brand->setObjectName("sidebarBrand");
    auto* caption = new QLabel("游戏性能工作台", sidebar);
    caption->setObjectName("sidebarCaption");
    navigation->addWidget(brand);
    navigation->addWidget(caption);
    navigation->addSpacing(30);

    homeButton = new QPushButton("主页", sidebar);
    homeButton->setObjectName("homeNavigationButton");
    gameTestButton = new QPushButton("性能测试", sidebar);
    gameTestButton->setObjectName("gameTestNavigationButton");
    overlayButton = new QPushButton("游戏监测", sidebar);
    overlayButton->setObjectName("overlayNavigationButton");
    for (auto* button : {homeButton, gameTestButton, overlayButton}) {
        button->setCheckable(true);
        button->setProperty("navigation", true);
        button->setMinimumHeight(46);
        navigation->addWidget(button);
    }
    navigation->addStretch();
    auto* version = new QLabel("本机工作台  ·  开发版本", sidebar);
    version->setObjectName("sidebarVersion");
    navigation->addWidget(version);

    auto* group = new QButtonGroup(this);
    group->setExclusive(true);
    group->addButton(homeButton, static_cast<int>(Page::Home));
    group->addButton(gameTestButton, static_cast<int>(Page::GameTest));
    group->addButton(overlayButton, static_cast<int>(Page::Overlay));

    // 上层白色工作面与底层浅色地板分离，边缘留白不会被 GPU 星图覆盖。
    contentSurface = new QFrame(this);
    contentSurface->setObjectName("workspaceSurface");
    auto* surfaceLayout = new QVBoxLayout(contentSurface);
    surfaceLayout->setContentsMargins(8, 8, 8, 8);
    surfaceLayout->setSpacing(0);
    pageStack = new QStackedWidget(contentSurface);
    pageStack->setObjectName("applicationPageStack");
    homePage->setObjectName("homePage");
    gameTestPage->setObjectName("gameTestPage");
    overlayPage->setObjectName("overlayPage");
    pageStack->addWidget(homePage);
    pageStack->addWidget(gameTestPage);
    pageStack->addWidget(overlayPage);
    // Quick 设置独立绘制，占位仅维持导航索引及历史。
    pageStack->addWidget(new QWidget(pageStack));
    // 测试历史由Quick独立页绘制，保留已有页面编号和导航回放。
    pageStack->addWidget(new QWidget(pageStack));
    // RTSS 专区在 Quick 场景绘制，隐藏的 Widgets 栈只保留导航编号。
    pageStack->addWidget(new QWidget(pageStack));
    surfaceLayout->addWidget(pageStack);
    // 用覆盖层做淡入，避免给整个页面加图形效果而吞掉子卡片的投影。
    transitionVeil = new PageTransitionVeil(pageStack);
    transitionVeil->setObjectName("pageTransitionVeil");
    transitionVeil->hide();
    pageStack->installEventFilter(this);
    pageAnimation = new QVariantAnimation(this);
    pageAnimation->setDuration(320);
    pageAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(pageAnimation, &QVariantAnimation::valueChanged, transitionVeil,
            [this](const QVariant& value) { transitionVeil->setOpacity(value.toReal()); });
    connect(pageAnimation, &QVariantAnimation::finished, transitionVeil, &QWidget::hide);

    connect(group, &QButtonGroup::idClicked, this, [this](int id) {
        setCurrentPage(static_cast<Page>(id));
    });
    positionLayers();
    setCurrentPage(Page::Home);
}

void ApplicationShell::setCurrentPage(Page page)
{
    const int index = static_cast<int>(page);
    const bool valid = (index >= 0 && index <= static_cast<int>(Page::Overlay))
        || (index >= static_cast<int>(Page::Settings) && index <= static_cast<int>(Page::Rtss));
    if (!valid) return;
    const bool changed = static_cast<int>(currentPage()) != index;
    if (changed && !replayingNavigation) {
        while (navigationHistory.size() > navigationIndex + 1) navigationHistory.removeLast();
        navigationHistory.append(page);
        navigationIndex = navigationHistory.size() - 1;
    }
    if (changed && pageAnimation) pageAnimation->stop();
    navigationPage = index;
    if (!dataOnlyNavigation) pageStack->setCurrentIndex(index > 2 ? index - 1 : index);
    homeButton->setChecked(page == Page::Home);
    gameTestButton->setChecked(page == Page::GameTest);
    overlayButton->setChecked(page == Page::Overlay);
    if (changed) {
        if (dataOnlyNavigation) {
            // 旧 QWidget 栈始终隐藏；勿让它在每次 Quick 导航时重排上百控件。
            emit currentPageChanged(page);
            return;
        }
        // Qt Quick 原生子窗口绘制在 QWidget 遮罩之上；进入主页时由场景图自身淡入。
        if (page == Page::Home) {
            transitionVeil->hide();
            emit currentPageChanged(page);
            return;
        }
        // 覆盖层从淡紫色渐隐，页面内容与阴影自身不被重新合成。
        transitionVeil->setGeometry(pageStack->rect());
        transitionVeil->raise(); transitionVeil->show();
        transitionVeil->setOpacity(0.65);
        pageAnimation->setStartValue(0.65);
        pageAnimation->setEndValue(0.0);
        pageAnimation->start();
        emit currentPageChanged(page);
    }
}

void ApplicationShell::goBack()
{
    if (!canGoBack()) return;
    replayingNavigation = true;
    setCurrentPage(navigationHistory[--navigationIndex]);
    replayingNavigation = false;
}

void ApplicationShell::goForward()
{
    if (!canGoForward()) return;
    replayingNavigation = true;
    setCurrentPage(navigationHistory[++navigationIndex]);
    replayingNavigation = false;
}

void ApplicationShell::toggleSidebar()
{
    sidebarVisible = !sidebarVisible;
    sidebar->setVisible(sidebarVisible);
    positionLayers();
}

void ApplicationShell::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    // 拖边不是切页动画，必须直接同步，而不是每条消息重启缓动。
    positionLayers();
}

void ApplicationShell::positionLayers()
{
    sidebar->setGeometry(8, 8, 212, qMax(0, height() - 16));
    const int left = sidebarVisible ? 224 : 12;
    const QRect target(left, 8, qMax(1, width() - left - 16), qMax(1, height() - 24));
    contentSurface->setGeometry(target);
}

QWidget* ApplicationShell::detachBusinessPage(Page page)
{
    // 业务页面仍使用原控件和信号。占位保持导航索引/历史稳定，不把主页外壳贴进 Quick。
    const int index = static_cast<int>(page);
    if (index <= 0 || index >= pageStack->count()) return nullptr;
    QWidget* content = pageStack->widget(index);
    pageStack->removeWidget(content);
    pageStack->insertWidget(index, new QWidget(pageStack));
    content->setParent(nullptr);
    return content;
}

bool ApplicationShell::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == pageStack && event->type() == QEvent::Resize && transitionVeil)
        transitionVeil->setGeometry(pageStack->rect());
    return QWidget::eventFilter(watched, event);
}

ApplicationShell::Page ApplicationShell::currentPage() const
{
    if (dataOnlyNavigation) return static_cast<Page>(navigationPage);
    const int index = pageStack->currentIndex();
    return static_cast<Page>(index > 2 ? index + 1 : index);
}

void ApplicationShell::setDataOnlyNavigation(bool enabled)
{
    navigationPage = static_cast<int>(currentPage());
    dataOnlyNavigation = enabled;
    if (enabled) {
        pageAnimation->stop(); transitionVeil->hide();
    } else pageStack->setCurrentIndex(navigationPage > 2 ? navigationPage - 1 : navigationPage);
}
