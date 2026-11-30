#pragma once

#include <QWidget>
#include <QList>

class QPushButton;
class QStackedWidget;
class QVariantAnimation;
class PageTransitionVeil;
class QEvent;
class QFrame;
class QResizeEvent;

/*
 * ApplicationShell
 *
 * 主窗口的页面外壳。它只负责左侧导航和页面切换，
 * 不参与采集、分析或历史读取业务。
 */
class ApplicationShell : public QWidget
{
    Q_OBJECT
public:
    enum class Page
    {
        Home = 0,
        GameTest,
        Overlay,
        Settings = 4,
        History,
        Rtss
    };

    ApplicationShell(QWidget* homePage,
                     QWidget* gameTestPage,
                     QWidget* overlayPage,
                     QWidget* parent = nullptr);

    void setCurrentPage(Page page);
    // Quick 已负责可见页面；隐藏外壳仅维护导航，不再触发 Widgets 布局/遮罩。
    void setDataOnlyNavigation(bool enabled);
    Page currentPage() const;
    void goBack();
    void goForward();
    bool canGoBack() const { return navigationIndex > 0; }
    bool canGoForward() const { return navigationIndex + 1 < navigationHistory.size(); }
    void toggleSidebar();
    QWidget* detachBusinessPage(Page page);

signals:
    void currentPageChanged(Page page);

private:
    void resizeEvent(QResizeEvent* event) override;
    void positionLayers();
    bool eventFilter(QObject* watched, QEvent* event) override;
    // 兼容 Widgets 外壳直接同步布局，不再让几何动画追赶原生窗口。
    QWidget* sidebar = nullptr;
    QFrame* contentSurface = nullptr;
    QList<Page> navigationHistory{Page::Home};
    int navigationIndex = 0;
    bool replayingNavigation = false;
    bool sidebarVisible = true;
    bool dataOnlyNavigation = false;
    int navigationPage = 0;
    QStackedWidget* pageStack = nullptr;
    QPushButton* homeButton = nullptr;
    QPushButton* gameTestButton = nullptr;
    QPushButton* overlayButton = nullptr;
    QVariantAnimation* pageAnimation = nullptr;
    PageTransitionVeil* transitionVeil = nullptr;
};
