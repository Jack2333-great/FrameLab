#include "QuickHomeSnapshot.h"
#include "GameArtwork.h"

#include "ui/HardwareOverview.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QtMath>

namespace {
QVariantMap row(const QString& title, const QString& glyph, const QString& value)
{
    return {{"title", title}, {"glyph", glyph}, {"value", value}};
}


}

QuickHomeSnapshot::QuickHomeSnapshot(QObject* parent, const QString& dataDirectory)
    : QObject(parent), dataRoot(dataDirectory.isEmpty()
          ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) : dataDirectory)
{
    artwork = new GameArtwork(this, dataRoot + "/game-artwork/v1");
    artwork->artworkReady = [this](const QString& name, const QString& path) {
        bool changed = false;
        for (auto& value : games) {
            auto game = value.toMap();
            if (game.value("name").toString().trimmed().compare(name.trimmed(), Qt::CaseInsensitive) != 0) continue;
            game["iconUrl"] = QUrl::fromLocalFile(path).toString();
            value = game;
            changed = true;
        }
        if (changed) emit historyChanged();
    };
    QStringList monitors;
    for (const QScreen* screen : QGuiApplication::screens()) {
        const QString name = screen->model().isEmpty() ? screen->name() : screen->model();
        monitors << QString("%1 · %2 × %3 · %4 Hz").arg(name)
            .arg(qRound(screen->size().width() * screen->devicePixelRatio()))
            .arg(qRound(screen->size().height() * screen->devicePixelRatio()))
            .arg(qRound(screen->refreshRate()));
    }
    hardware = {
        row("处理器", "C", "正在读取处理器…"),
        row("显卡", "G", "正在读取图形适配器…"),
        row("主板", "M", "正在读取主板…"),
        row("内存 · 容量 / 型号 / 频率", "R", "正在读取内存…"),
        row("显示器", "D", monitors.isEmpty() ? "未检测到显示器" : monitors.join("；")),
        row("网络", "N", "正在读取物理网卡…"),
        row("存储", "S", "正在读取物理磁盘…")
    };
    setStatus("只读对照 · 正在读取本机数据");
}

QuickHomeSnapshot::~QuickHomeSnapshot()
{
    // 主页关闭时主动回收异步探测，避免正在运行的 QProcess 留到 QObject 析构。
    if (hardwareProbe && hardwareProbe->state() != QProcess::NotRunning) {
        hardwareProbe->disconnect(this);
        hardwareProbe->kill();
        hardwareProbe->waitForFinished(1000);
    }
}

bool QuickHomeSnapshot::isHardwareProbeRunning() const
{
    return hardwareProbe && hardwareProbe->state() != QProcess::NotRunning;
}

QVariantList QuickHomeSnapshot::hardwareSections() const
{
    // 使用现有格式器生成的段落边界，完整保留插槽、分区和设备名称；不重新探测。
    QVariantList sections;
    for (const QString& block : details.split("\n\n", Qt::SkipEmptyParts)) {
        const int split = block.indexOf('\n');
        if (split >= 0) sections.append(QVariantMap{{"title", block.left(split)}, {"value", block.mid(split + 1)}});
    }
    if (sections.isEmpty()) for (const auto& value : hardware) sections.append(value);
    else {
        sections.append(QVariantMap{{"title", "显卡 · DXGI 专用显存"}, {"value", hardware.value(1).toMap().value("value")}});
        sections.append(QVariantMap{{"title", "当前活动显示器"}, {"value", hardware.value(4).toMap().value("value")}});
    }
    return sections;
}

void QuickHomeSnapshot::setHardwareValue(int index, const QString& value)
{
    if (index < 0 || index >= hardware.size()) return;
    QVariantMap item = hardware[index].toMap();
    item["value"] = value.trimmed().isEmpty() ? QString("信息暂不可用") : value.trimmed();
    hardware[index] = item;
    emit hardwareRowsChanged();
}

void QuickHomeSnapshot::setStatus(const QString& value)
{
    if (statusText == value) return;
    statusText = value;
    emit statusChanged();
}

void QuickHomeSnapshot::startHardwareProbe()
{
    if (hardwareProbe) return;
    hardwareProbe = new QProcess(this);
    auto* deadline = new QTimer(hardwareProbe);
    deadline->setSingleShot(true);
    connect(deadline, &QTimer::timeout, hardwareProbe, &QProcess::kill);
    connect(hardwareProbe, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) setStatus("硬件探测无法启动；历史仍可对照");
    });
    connect(hardwareProbe, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, deadline](int exitCode, QProcess::ExitStatus) {
        deadline->stop();
        const auto object = QJsonDocument::fromJson(hardwareProbe->readAllStandardOutput()).object();
        if (exitCode != 0 || object.isEmpty()) {
            setStatus("硬件探测未完成；保留已读取信息");
            return;
        }
        const HardwareOverview overview = HardwareOverview::fromJson(object);
        details = overview.details;
        setHardwareValue(0, overview.cpu);
        extendedCpuReady = !overview.cpu.isEmpty();
        const QString adapters = HardwareOverview::graphicsAdapters();
        setHardwareValue(1, adapters.isEmpty() ? overview.gpu : adapters);
        extendedGpuReady = !adapters.isEmpty() || !overview.gpu.isEmpty();
        setHardwareValue(2, overview.board);
        setHardwareValue(3, overview.memory);
        setHardwareValue(5, overview.network);
        setHardwareValue(6, overview.storage);
        setStatus("只读对照 · 硬件与本地历史已读取");
    });
#ifdef Q_OS_WIN
    // 与正式主页复用同一只读 CIM 命令，放在子进程中避免阻塞 Qt Quick 渲染线程。
    hardwareProbe->start("powershell.exe", {"-NoProfile", "-NonInteractive", "-Command",
                                       HardwareOverview::windowsProbeCommand()});
    deadline->start(20000);
#else
    setStatus("当前平台未提供详细硬件探测");
#endif
}

void QuickHomeSnapshot::setHardware(const QString& cpuName, const QString& gpuName)
{
    if (!extendedCpuReady) setHardwareValue(0, cpuName.isEmpty() ? "Unknown" : cpuName);
    if (extendedGpuReady) return;
    // 测试环境中的多显卡列表优先展示独显，详细列表仍由硬件探测补全。
    QString preferred = gpuName;
    for (const QString& adapter : gpuName.split(" / ", Qt::SkipEmptyParts)) {
        if (adapter.contains("NVIDIA", Qt::CaseInsensitive)
            || adapter.contains("Radeon", Qt::CaseInsensitive)) {
            preferred = adapter;
            break;
        }
    }
    setHardwareValue(1, preferred.isEmpty() ? "Unknown" : preferred);
}

void QuickHomeSnapshot::setHistory(const std::vector<BenchmarkSession>& sessions)
{
    // 与旧主页保持相同来源过滤和同游戏去重；输入由现有后台历史线程提供。
    QVariantList latest;
    QSet<QString> keys;
    int nativeCount = 0;
    for (const BenchmarkSession& session : sessions) {
        if (session.importedRecord
            || (session.dataSource != BenchmarkDataSource::PresentMon
                && session.dataSource != BenchmarkDataSource::DevelopmentSimulation)) continue;
        ++nativeCount;
        // 与历史仓库的 gameKey 保持同一规范；模型只需这一条规则，不引入写入仓库。
        const QString normalized = session.gameName.trimmed().toCaseFolded();
        const QString key = normalized == "unknown" ? QString() : normalized;
        if (key.isEmpty() || keys.contains(key)) continue;
        keys.insert(key);
        if (latest.size() < 5) {
            latest << QVariantMap{{"name", session.gameName}, {"iconUrl", QUrl::fromLocalFile(artwork->request(session.gameName)).toString()},
                                  {"when", session.testTime.toLocalTime().toString("MM-dd HH:mm")},
                                  {"fps", session.result.averageFps}};
        }
    }
    games = latest;
    tests = nativeCount;
    distinctGames = keys.size();
    emit historyChanged();
}

void QuickHomeSnapshot::setHistoryCounts(int testCount,int gameCount)
{
    // 最新五款游戏与全库计数独立，不能用截断的列表计算总数。
    tests=qMax(0,testCount);distinctGames=qMax(0,gameCount);emit historyChanged();
}


void QuickHomeSnapshot::refreshHistory()
{
    QVariantList newGames;
    QSet<QString> gameKeys;
    int newTests = 0;
    const QString databasePath = QDir(dataRoot).filePath("history/frame-lab.sqlite");
    const QString connectionName = "quick-home-readonly";
    if (QFileInfo::exists(databasePath)) {
        // 独立连接只读打开正式 SQLite；绝不创建表或写入用户历史。
        {
            QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", connectionName);
            database.setDatabaseName(databasePath);
            database.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000");
            if (database.open()) {
                QSqlQuery query(database);
                query.setForwardOnly(true);
                // 正式库读摘要；只有尚未迁移的旧库/独立对照程序才用旧格式只读兼容。
                const bool summaryReady=query.exec("SELECT metadata FROM benchmark_summaries WHERE id NOT IN (SELECT id FROM benchmark_trash) ORDER BY test_time_ms DESC,id");
                if (summaryReady || query.exec("SELECT payload FROM benchmark_sessions ORDER BY test_time_ms DESC")) {
                    while (query.next()) {
                        const QJsonObject document = QJsonDocument::fromJson(query.value(0).toByteArray()).object();
                        const QJsonObject format = document.value("format").toObject();
                        const QJsonObject session = document.value("session").toObject();
                        const QString source = format.value("dataSource").toString();
                        const QString name = session.value("gameName").toString().trimmed();
                        if (format.value("importedRecord").toBool()
                            || (source != "presentmon" && source != "development-simulation")
                            || name.isEmpty() || name.compare("Unknown", Qt::CaseInsensitive) == 0) continue;
                        ++newTests;
                        const QString key = name.toCaseFolded();
                        if (gameKeys.contains(key)) continue;
                        gameKeys.insert(key);
                        if (newGames.size() >= 5) continue;
                        const QDateTime when = QDateTime::fromString(session.value("testTime").toString(), Qt::ISODateWithMs);
                        newGames << QVariantMap{{"name", name}, {"iconUrl", QUrl::fromLocalFile(artwork->request(name)).toString()},
                                                {"when", when.toLocalTime().toString("MM-dd HH:mm")},
                                                {"fps", document.value("result").toObject().value("averageFps").toDouble()}};
                    }
                }
                database.close();
            } else {
                setStatus("本机历史库暂不可读；硬件信息仍可对照");
            }
        }
        QSqlDatabase::removeDatabase(connectionName);
    }
    tests = newTests;
    distinctGames = gameKeys.size();
    games = newGames;
    emit historyChanged();
}
