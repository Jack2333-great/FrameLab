#include "GameArtwork.h"
#include "HomePage.h"

#include <QDir>
#include <QDialog>
#include <QDialogButtonBox>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QFile>
#include <QGuiApplication>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkInterface>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegion>
#include <QResizeEvent>
#include <QShowEvent>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QStorageInfo>
#include <QTimer>
#include <QVBoxLayout>
#include <QtMath>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include "core/BenchmarkHistoryStore.h"
#include "ui/CardShadow.h"
#include "ui/HardwareOverview.h"

namespace {
// 父页和不透明星图使用同一坐标系的渐变。子区自行覆盖背景，避免 Qt 为透明
// 星图反复回溯重画父页，也避免局部更新时把旧的光晕/文字混入新尺寸。
void paintHomeBackground(QPainter& painter, const QRect& bounds, int pageWidth, int offsetX = 0)
{
    QLinearGradient gradient(-offsetX, 0, pageWidth - offsetX, 0);
    gradient.setColorAt(0, QColor("#f7f6fc"));
    gradient.setColorAt(.42, QColor("#f7f6fc"));
    gradient.setColorAt(.48, QColor("#e9e3f5"));
    gradient.setColorAt(.52, QColor("#aea0d3"));
    gradient.setColorAt(.56, QColor("#66598d"));
    gradient.setColorAt(.60, QColor("#282247"));
    gradient.setColorAt(.69, QColor("#211b3e"));
    gradient.setColorAt(1, QColor("#14142f"));
    painter.fillRect(bounds, gradient);
}

// 卡片的高光与柔和投影提供高度，不只靠颜色区分组件。
void raiseCard(QWidget* widget)
{
    widget->setProperty("dashboardCard", true);
    installCardShadow(widget);
}

QWidget* hardwareRow(const QString& title, const QString& glyph, QLabel*& value, QWidget* parent)
{
    auto* row = new QWidget(parent);
    row->setProperty("hardwareRow", true);
    // 内容按自身高度排列，额外窗口高度交给卡片底部留白。
    // 否则布局会把每一像素高度轮流分给各行，拖动时所有文字会交替跳动。
    row->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    auto* horizontal = new QHBoxLayout(row);
    horizontal->setContentsMargins(0, 6, 0, 6);
    horizontal->setSpacing(11);
    auto* icon = new QLabel(glyph, row);
    icon->setProperty("hardwareGlyph", true);
    icon->setAlignment(Qt::AlignCenter);
    icon->setFixedSize(28, 28);
    auto* detail = new QVBoxLayout;
    detail->setSpacing(1);
    auto* heading = new QLabel(title, row);
    heading->setProperty("hardwareCaption", true);
    value = new QLabel("检测中…", row);
    value->setProperty("hardwareValue", true);
    value->setTextFormat(Qt::PlainText);
    value->setWordWrap(true);
    detail->addWidget(heading);
    detail->addWidget(value);
    horizontal->addWidget(icon, 0, Qt::AlignTop);
    horizontal->addLayout(detail, 1);
    return row;
}


}

// 星图从真实历史会话生成，不把示例游戏硬编码进主页。
class GameSpaceWidget : public QWidget
{
public:
    struct Game { QString name; QPixmap icon; QString when; double fps = 0; };
    explicit GameSpaceWidget(QWidget* parent = nullptr) : QWidget(parent)
    {
        setMinimumWidth(360);
        // 普通子控件直接沿用父页渐变；透明顶层窗口属性会让缩放时多一次背景合成。
        setAttribute(Qt::WA_OpaquePaintEvent);
        browse = new QPushButton("全部历史 ↗", this);
        browse->setObjectName("homeBrowseHistoryButton");
        browse->setStyleSheet("QPushButton { color:#f5efff; background:rgba(223,202,255,30);"
                              "border:1px solid #756392; border-radius:7px; padding:5px 9px; }"
                              "QPushButton:hover { background:#5a4781; }");
        // 空星图提供与左侧相同的测试入口；出现真实历史后自动让位给游戏图标。
        firstTest = new QPushButton("开始第一次测试  ↗", this);
        firstTest->setObjectName("homeFirstTestButton");
        firstTest->setStyleSheet("QPushButton { color:#f9f5ff;"
                                 "background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #7758bd,stop:1 #523889);"
                                 "border:1px solid #b79ae9; border-radius:9px; padding:10px 18px; }"
                                 "QPushButton:hover { background:#8061c4; }"
                                 "QPushButton:pressed { background:#4d367d; }");
        timer = new QTimer(this);
        timer->setInterval(55);
        connect(timer, &QTimer::timeout, this, [this] {
            // 只有浮动游戏所在的区域变化；星空、标题和底部摘要保持缓存。
            const double previous = phase;
            phase += 0.028;
            QRegion dirty;
            for (int i = 0; i < qMin(games.size(), 5); ++i) {
                dirty += gameBounds(i, previous);
                dirty += gameBounds(i, phase);
            }
            update(dirty);
        });
    }
    void setGames(const QVector<Game>& items)
    {
        games = items;
        // 历史变化时一次性读取/缩放图标；paintEvent 不访问磁盘。
        // 保留封面像素供高 DPI 屏幕采样，绘制时保持 2:3 比例。
        firstTest->setVisible(games.isEmpty());
        positionButtons();
        if (isVisible() && !games.isEmpty()) timer->start(); else timer->stop();
        update();
    }
    void updateArtwork(const QString& name, const QString& path)
    {
        for (auto& game : games)
            if (game.name.trimmed().compare(name.trimmed(), Qt::CaseInsensitive) == 0)
                game.icon = QPixmap(path);
        update();
    }
    QPushButton* historyButton() const { return browse; }
    QPushButton* firstTestButton() const { return firstTest; }
protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QWidget::resizeEvent(event);
        positionButtons();
    }
    void showEvent(QShowEvent* event) override
    {
        QWidget::showEvent(event);
        if (!games.isEmpty()) timer->start();
    }
    void hideEvent(QHideEvent* event) override
    {
        timer->stop();
        QWidget::hideEvent(event);
    }
    void paintEvent(QPaintEvent* event) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setClipRegion(event->region());
        paintHomeBackground(p, rect(), parentWidget()->width(), x());
        paintStaticArtwork(p);
        const double w = width(), h = height();
        QFont smallFont = font(); smallFont.setPointSize(9);
        if (games.isEmpty()) return;
        const int count = qMin(games.size(), 5);
        for (int i = 0; i < count; ++i) {
            const QPointF center = gameCenter(i, phase);
            QRadialGradient glow(center, 57);
            glow.setColorAt(0, QColor(181, 143, 255, 80)); glow.setColorAt(1, Qt::transparent);
            p.setPen(Qt::NoPen); p.setBrush(glow); p.drawEllipse(center, 57, 57);
            const QRect iconRect(qRound(center.x()) - 32, qRound(center.y()) - 56, 64, 96);
            QPainterPath clip; clip.addRoundedRect(iconRect, 9, 9);
            p.save(); p.setClipPath(clip);
            const QPixmap& icon = games[i].icon;
            if (!icon.isNull()) {
                p.drawPixmap(iconRect, icon);
            } else {
                QLinearGradient fallback(iconRect.topLeft(), iconRect.bottomRight());
                fallback.setColorAt(0, QColor("#9272cd")); fallback.setColorAt(1, QColor("#382755"));
                p.fillRect(iconRect, fallback);
                p.setPen(Qt::white); QFont symbol = font(); symbol.setPointSize(23); p.setFont(symbol);
                p.drawText(iconRect, Qt::AlignCenter, QString::fromUtf8("🎮"));
            }
            p.restore();
            p.setBrush(Qt::NoBrush); p.setPen(QPen(QColor(243, 232, 255, 175), 1.5));
            p.drawRoundedRect(iconRect, 9, 9);
            p.setFont(smallFont); p.setPen(Qt::white);
            const QString label = QFontMetrics(smallFont).elidedText(games[i].name, Qt::ElideRight, 128);
            p.drawText(QRectF(center.x() - 69, center.y() + 46, 138, 22), Qt::AlignCenter, label);
        }
    }
private:
    void positionButtons()
    {
        browse->move(width() - browse->width() - 25, 27);
        // 按实际可用高度定位，避免小窗口中说明文字与按钮重叠或按钮越界。
        firstTest->adjustSize();
        const int textBottom = qRound(height() * .66) + 69;
        const int preferredTop = qMax(qRound(height() * .78), textBottom);
        const int buttonTop = qMin(preferredTop, height() - firstTest->height() - 24);
        firstTest->move((width() - firstTest->width()) / 2, qMax(0, buttonTop));
    }
    QPointF gameCenter(int i, double angle) const
    {
        const double w = width(), h = height();
        const QPointF places[] = {{w * .27, h * .32}, {w * .77, h * .42}, {w * .43, h * .74},
                                   {w * .78, h * .74}, {w * .18, h * .58}};
        // 游戏名比图标更宽，窄窗口中把星球中心约束在左右安全区。
        return {qBound(72.0, places[i].x() + qSin(angle + i * 1.8) * 5, w - 72.0),
                places[i].y() + qCos(angle + i * 1.8) * 8};
    }
    QRect gameBounds(int i, double angle) const
    {
        const QPointF center = gameCenter(i, angle);
        return QRect(qFloor(center.x()) - 75, qFloor(center.y()) - 64, 150, 142);
    }
    void paintStaticArtwork(QPainter& p)
    {
        if (size().isEmpty()) return;
        const double w = width(), h = height();
        // 直接绘制稀疏的星点和星球，不在每次缩放时分配整页大小的图像缓存。
        // QPainter 已限制在脏区，动画仅重画图标附近。
        for (int i = 0; i < 80; ++i) {
            const double x = w * (0.12 + 0.86 * double((i * 73) % 101) / 101.0);
            const double y = h * (0.08 + 0.84 * double((i * 47) % 97) / 97.0);
            p.setPen(Qt::NoPen); p.setBrush(QColor(221, 205, 255, 45 + (i % 5) * 15));
            p.drawEllipse(QPointF(x, y), i % 9 == 0 ? 1.8 : 0.8, i % 9 == 0 ? 1.8 : 0.8);
        }
        const QPointF planet(w * .51, h * .45);
        // 球体、光晕和轨道共享一个等比尺度；不能分别乘窗口宽、高。
        const qreal scale = qBound(0.72, qMin(w / 580.0, h / 700.0), 1.4);
        const qreal radius = 77 * scale;
        QRadialGradient halo(planet, 220 * scale);
        halo.setColorAt(0, QColor(159, 109, 241, 105)); halo.setColorAt(1, Qt::transparent);
        p.setBrush(halo); p.drawEllipse(planet, 220 * scale, 220 * scale);
        QRadialGradient sphere(planet - QPointF(30, 32) * scale, radius * 1.5);
        sphere.setColorAt(0, QColor("#b6a0ef")); sphere.setColorAt(.46, QColor("#6450a1"));
        sphere.setColorAt(1, QColor("#1a1835"));
        p.setBrush(sphere); p.drawEllipse(planet, radius, radius);
        p.setPen(QPen(QColor(210, 187, 255, 50), 1)); p.setBrush(Qt::NoBrush);
        p.drawEllipse(planet, 157 * scale, 133 * scale);
        QFont heading = font(); heading.setPointSize(17); heading.setBold(true);
        p.setFont(heading); p.setPen(QColor("#f8f4ff"));
        p.drawText(QRectF(26, 27, w - 45, 35), "最近测试的游戏");
        QFont smallFont = font(); smallFont.setPointSize(9);
        p.setFont(smallFont); p.setPen(QColor("#c8bbe1"));
        p.drawText(QRectF(27, 65, w - 45, 25), "每颗星球代表一款曾测试的游戏");
        if (games.isEmpty()) {
            QFont emptyHeading = font(); emptyHeading.setPointSize(13); emptyHeading.setBold(true);
            p.setFont(emptyHeading);
            p.setPen(QColor("#e9dfff"));
            // 与 QWidget 按钮一样对齐到逻辑像素，避免文字基线反复落在小数像素。
            const int textTop = qRound(h * .66);
            p.drawText(QRect(25, textTop, int(w) - 50, 28), Qt::AlignCenter,
                       "你的游戏星图，从第一场测试开始");
            p.setFont(smallFont); p.setPen(QColor("#c8bbe1"));
            p.drawText(QRect(30, textTop + 31, int(w) - 60, 38),
                       Qt::AlignCenter | Qt::TextWordWrap,
                       "完成测试后，这里会点亮真实游戏图标与表现摘要。");
        } else {
            const Game& latest = games.first();
            const QRectF footer(24, h - 104, w - 48, 73);
            p.setBrush(QColor(79, 58, 125, 178)); p.setPen(QColor(216, 196, 255, 85));
            p.drawRoundedRect(footer, 12, 12);
            p.setPen(Qt::white); heading.setPointSize(10); p.setFont(heading);
            p.drawText(footer.adjusted(17, 12, -14, -38), QFontMetrics(heading).elidedText(latest.name, Qt::ElideRight, int(footer.width()) - 31));
            p.setPen(QColor("#d9cdeb")); p.setFont(smallFont);
            p.drawText(footer.adjusted(17, 36, -14, -8),
                       QString("最近一次测试 · 平均 %1 FPS · %2").arg(latest.fps, 0, 'f', 1).arg(latest.when));
        }
    }
    QVector<Game> games;
    double phase = 0;
    QPushButton* browse = nullptr;
    QPushButton* firstTest = nullptr;
    QTimer* timer = nullptr;
};

HomePage::HomePage(QWidget* parent) : QWidget(parent)
{
    setAttribute(Qt::WA_StyledBackground, false);
    // paintEvent 每次覆盖整页渐变，明确告知 Qt 不必先擦除再重绘。
    setAttribute(Qt::WA_OpaquePaintEvent);
    auto* columns = new QHBoxLayout(this);
    columns->setContentsMargins(0, 0, 0, 0); columns->setSpacing(0);
    auto* left = new QWidget(this);
    left->setObjectName("homeLeftColumn");
    left->setMinimumWidth(470);
    auto* root = new QVBoxLayout(left);
    root->setContentsMargins(30, 26, 20, 24); root->setSpacing(16);
    auto* title = new QLabel("概览", left); title->setProperty("pageTitle", true);
    auto* subtitle = new QLabel("你的电脑与游戏测试，一目了然。", left);
    subtitle->setProperty("pageSubtitle", true);
    auto* start = new QPushButton("开始游戏测试", left);
    start->setObjectName("homeStartTestButton"); start->setProperty("primary", true);
    auto* heading = new QVBoxLayout; heading->setSpacing(2);
    heading->addWidget(title); heading->addWidget(subtitle);
    auto* intro = new QHBoxLayout; intro->addLayout(heading, 1); intro->addWidget(start);
    root->addLayout(intro);

    auto* counters = new QWidget(left); raiseCard(counters);
    counters->setObjectName("homeCountersCard");
    auto* counterLayout = new QHBoxLayout(counters); counterLayout->setContentsMargins(13, 10, 13, 10);
    auto counter = [counters, counterLayout](const QString& caption, QLabel*& value, const char* objectName) {
        auto* cell = new QWidget(counters);
        auto* layout = new QVBoxLayout(cell); layout->setContentsMargins(9, 2, 9, 2); layout->setSpacing(1);
        auto* text = new QLabel(caption, cell); text->setProperty("cardCaption", true);
        value = new QLabel("0", cell); value->setObjectName(objectName); value->setProperty("cardValue", true);
        layout->addWidget(text); layout->addWidget(value); counterLayout->addWidget(cell, 1);
    };
    counter("本机测试", testCount, "homeTestCountLabel");
    counter("测试游戏", gameCount, "homeGameCountLabel");
    root->addWidget(counters);

    auto* hardware = new QWidget(left); hardware->setProperty("dashboardCard", true);
    hardware->setObjectName("homeHardwareCard");
    auto* hardwareLayout = new QVBoxLayout(hardware);
    hardwareLayout->setContentsMargins(19, 16, 19, 14); hardwareLayout->setSpacing(0);
    auto* hardwareHeading = new QLabel("这台电脑", hardware); hardwareHeading->setProperty("sectionTitle", true);
    auto* hardwareHeader = new QHBoxLayout;
    hardwareHeader->addWidget(hardwareHeading, 1);
    auto* details = new QPushButton("硬件详情 ↗", hardware);
    details->setObjectName("homeHardwareDetailsButton");
    hardwareHeader->addWidget(details);
    hardwareLayout->addLayout(hardwareHeader);
    connect(details, &QPushButton::clicked, this, [this] {
        auto* dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setObjectName("hardwareDetailsDialog");
        dialog->setWindowTitle("这台电脑 · 硬件详情");
        dialog->resize(740, 660);
        auto* layout = new QVBoxLayout(dialog);
        auto* text = new QPlainTextEdit(dialog);
        text->setReadOnly(true);
        text->setPlainText((hardwareDetails.isEmpty() ? QString("硬件信息正在后台探测，稍后重新打开即可。") : hardwareDetails)
            + "\n\n显卡（DXGI 专用显存，受驱动保留内存影响，可能小于产品标称容量）\n" + gpuValue->text()
            + "\n\n当前活动显示器\n" + monitorValue->text());
        layout->addWidget(text);
        auto* close = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
        connect(close, &QDialogButtonBox::rejected, dialog, &QDialog::close);
        layout->addWidget(close);
        dialog->show();
    });
    auto addHardware = [hardware, hardwareLayout](const QString& caption, const QString& glyph, QLabel*& value, const char* name) {
        hardwareLayout->addWidget(hardwareRow(caption, glyph, value, hardware)); value->setObjectName(name);
    };
    addHardware("处理器", "C", cpuValue, "homeCpuValue");
    addHardware("显卡", "G", gpuValue, "homeGpuValue");
    addHardware("主板", "M", motherboardValue, "homeMotherboardValue");
    addHardware("内存 · 容量 / 型号 / 频率", "R", memoryValue, "homeMemoryValue");
    addHardware("显示器", "D", monitorValue, "homeMonitorValue");
    addHardware("网络", "N", networkValue, "homeNetworkValue");
    addHardware("存储", "S", storageValue, "homeStorageValue");
    hardwareLayout->addStretch();
    // 多显卡/多磁盘可能增加行数；卡片内滚动，不撑大窗口最小尺寸或挤压星图。
    auto* hardwareScroll = new QScrollArea(left);
    hardwareScroll->setObjectName("homeHardwareScroll");
    hardwareScroll->setFrameShape(QFrame::NoFrame);
    hardwareScroll->setWidgetResizable(true);
    hardwareScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    hardwareScroll->setStyleSheet("QScrollArea { background:transparent; border:0; }");
    hardwareScroll->viewport()->setAutoFillBackground(false);
    hardwareScroll->setWidget(hardware);
    installCardShadow(hardwareScroll);
    root->addWidget(hardwareScroll, 1);
    recentGames = new QLabel(left); recentGames->setObjectName("homeRecentGamesLabel"); recentGames->hide();
    auto* refresh = new QPushButton("刷新历史概况", left); refresh->setObjectName("homeRefreshButton");
    root->addWidget(refresh, 0, Qt::AlignLeft);
    columns->addWidget(left, 49);
    gameSpace = new GameSpaceWidget(this); gameSpace->setObjectName("homeGameSpace");
    columns->addWidget(gameSpace, 51);
    connect(gameSpace->historyButton(), &QPushButton::clicked, this, &HomePage::browseHistoryRequested);
    connect(gameSpace->firstTestButton(), &QPushButton::clicked, this, &HomePage::startTestRequested);
    connect(start, &QPushButton::clicked, this, &HomePage::startTestRequested);
    connect(refresh, &QPushButton::clicked, this, &HomePage::refreshRequested);
    artwork = new GameArtwork(this);
    artwork->artworkReady = [this](const QString& name, const QString& path) {
        gameSpace->updateArtwork(name, path);
    };
    setHistory({}); loadExtendedHardware();
}

void HomePage::paintEvent(QPaintEvent*)
{
    // 整张主页由一层连续渐变绘制，左右列没有各自的底色或接缝。
    QPainter painter(this);
    paintHomeBackground(painter, rect(), width());
}

HomePage::~HomePage()
{
    // 先断开回调再销毁子控件：QProcess 被销毁时也可能发出 finished/errorOccurred。
    // 此时不能再让回调访问已经进入析构流程的硬件标签。
    if (auto* probe = findChild<QProcess*>("homeHardwareProbe")) {
        probe->disconnect(this);
        if (probe->state() != QProcess::NotRunning) {
            probe->kill();
            probe->waitForFinished(1000);
        }
    }
}

void HomePage::loadExtendedHardware()
{
    QStringList monitors;
    for (const QScreen* screen : QGuiApplication::screens())
        monitors << QString("%1 · %2 × %3 · %4 Hz").arg(screen->model().isEmpty() ? screen->name() : screen->model())
                    .arg(qRound(screen->size().width() * screen->devicePixelRatio()))
                    .arg(qRound(screen->size().height() * screen->devicePixelRatio()))
                    .arg(qRound(screen->refreshRate()));
    monitorValue->setText(monitors.isEmpty() ? "未检测到显示器" : monitors.join("；"));
    QStringList networks;
    for (const auto& nic : QNetworkInterface::allInterfaces()) {
        if (nic.flags().testFlag(QNetworkInterface::IsLoopBack) || !nic.flags().testFlag(QNetworkInterface::IsUp)
            || !nic.flags().testFlag(QNetworkInterface::CanBroadcast)
            || nic.humanReadableName().contains(QRegularExpression("isatap|vEthernet|WSL|Hyper-V|VPN|Virtual|Tunnel", QRegularExpression::CaseInsensitiveOption))) continue;
        networks << nic.humanReadableName();
        if (networks.size() == 2) break;
    }
    networkValue->setText(networks.isEmpty() ? "物理网卡信息检测中…" : networks.join("；"));
    const QStorageInfo disk = QStorageInfo::root();
    storageValue->setText(disk.isValid() ? QString("系统分区 %1 · %2 GB（磁盘型号检测中）").arg(disk.rootPath()).arg(disk.bytesTotal() / 1000000000) : "未读取到系统分区");
#ifdef Q_OS_WIN
    // Windows 等待物理设备探测，不能短暂把接口别名（例如 Meta）当作网卡型号。
    networkValue->setText("物理网卡检测中…");
    storageValue->setText("物理磁盘型号与容量检测中…");
    MEMORYSTATUSEX memory{}; memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory))
        memoryValue->setText(QString("%1 GB · 正在读取型号与频率…").arg(qRound64(memory.ullTotalPhys / 1073741824.0)));
    // WMI 查询异步执行，避免硬件枚举阻塞界面和动效。
    auto* probe = new QProcess(this);
    probe->setObjectName("homeHardwareProbe");
    auto* deadline = new QTimer(probe);
    deadline->setSingleShot(true);
    connect(deadline, &QTimer::timeout, probe, &QProcess::kill);
    connect(probe, &QProcess::errorOccurred, this, [this, probe](QProcess::ProcessError error) {
        hardwareDetails = "硬件探测未完成；保留已获得的信息。重启应用可重试。";
        if (error == QProcess::FailedToStart) {
            motherboardValue->setText("主板信息暂不可用");
            networkValue->setText("物理网卡信息暂不可用");
            probe->deleteLater();
        }
    });
    connect(probe, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, probe](int exitCode, QProcess::ExitStatus) {
        const auto parsed = QJsonDocument::fromJson(probe->readAllStandardOutput()).object();
        if (exitCode == 0 && !parsed.isEmpty()) {
            const auto overview = HardwareOverview::fromJson(parsed);
            hardwareDetails = overview.details;
            auto setKnown = [](QLabel* label, const QString& value) {
                label->setText(value.isEmpty() ? QString("信息暂不可用") : value);
                label->setToolTip(label->text());
            };
            setKnown(motherboardValue, overview.board);
            setKnown(memoryValue, overview.memory);
            setKnown(networkValue, overview.network);
            setKnown(storageValue, overview.storage);
            if (!overview.cpu.isEmpty()) { setKnown(cpuValue, overview.cpu); extendedCpuReady = true; }
            const QString dxgi = HardwareOverview::graphicsAdapters();
            const QString graphics = dxgi.isEmpty() ? overview.gpu : dxgi;
            if (!graphics.isEmpty()) { setKnown(gpuValue, graphics); extendedGpuReady = true; }
        } else {
            motherboardValue->setText("主板信息暂不可用");
            memoryValue->setText(memoryValue->text().section(" · ", 0, 0));
            hardwareDetails = "本次详细硬件探测失败或超时；以下为已经获得的基础信息。";
        }
        probe->deleteLater();
    });
    probe->start("powershell.exe", {"-NoProfile", "-NonInteractive", "-Command",
        HardwareOverview::windowsProbeCommand()});
    deadline->start(20000);
#else
    motherboardValue->setText("当前平台未提供主板探测");
    memoryValue->setText("当前平台未提供内存型号探测");
#endif
}


void HomePage::setHardware(const QString& cpuName, const QString& gpuName)
{
    if (!extendedCpuReady) cpuValue->setText(cpuName.trimmed().isEmpty() ? "Unknown" : cpuName);
    // 首页优先展示独立显卡，完整适配器列表仍保留在测试环境编辑器中。
    const QStringList adapters = gpuName.split(" / ", Qt::SkipEmptyParts);
    QString preferred = gpuName;
    for (const QString& adapter : adapters) {
        if (adapter.contains("NVIDIA", Qt::CaseInsensitive)
            || adapter.contains("Radeon", Qt::CaseInsensitive)) {
            preferred = adapter;
            break;
        }
    }
    if (!extendedGpuReady) gpuValue->setText(preferred.trimmed().isEmpty() ? "Unknown" : preferred);
}

void HomePage::setHistory(const std::vector<BenchmarkSession>& sessions)
{
    QSet<QString> games;
    QStringList recent;
    QVector<GameSpaceWidget::Game> icons;
    int nativeCount = 0;
    for (const auto& session : sessions) {
        // 外部导入不算“本平台完成的测试”；开发模拟仍可作为开发历史显示。
        if (session.importedRecord) continue;
        if (session.dataSource != BenchmarkDataSource::PresentMon
            && session.dataSource != BenchmarkDataSource::DevelopmentSimulation) continue;
        ++nativeCount;
        const QString key = BenchmarkHistoryStore::gameKey(session.gameName);
        if (!key.isEmpty() && !games.contains(key)) {
            games.insert(key);
            if (recent.size() < 5) {
                recent << session.gameName;
                icons.push_back({session.gameName, QPixmap(artwork->request(session.gameName)),
                                 session.testTime.toLocalTime().toString("MM-dd HH:mm"),
                                 session.result.averageFps});
            }
        }
    }
    testCount->setText(QString::number(nativeCount));
    gameCount->setText(QString::number(games.size()));
    recentGames->setText(recent.isEmpty() ? "还没有本平台测试记录。" : recent.join("  ·  "));
    gameSpace->setGames(icons);
}
