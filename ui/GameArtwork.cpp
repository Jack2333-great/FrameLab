#include "GameArtwork.h"
#include "core/BoundedNetworkReply.h"
#include "core/GameIdentity.h"

#include <QBuffer>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

namespace {
constexpr qint64 maximumBytes = 4 * 1024 * 1024;
QString key(const QString& name) { return GameIdentity::key(name); }
bool coverSize(const QSize& size, int minimumWidth)
{
    return size.width() >= minimumWidth && size.height() >= minimumWidth * 3 / 2
        && size.width() <= 4096 && size.height() <= 4096
        && qAbs(size.width() * 3 - size.height() * 2) <= 6;
}
}

GameArtwork::GameArtwork(QObject* parent, const QString& cacheDirectory,
                         const QString& steamDirectory, QNetworkAccessManager* network)
    : QObject(parent), steamRoot(steamDirectory), cacheRoot(cacheDirectory),
      manager(network ? network : new QNetworkAccessManager(this))
{
    if (steamRoot.isEmpty()) {
#ifdef Q_OS_WIN
        QSettings steam("HKEY_CURRENT_USER\\Software\\Valve\\Steam", QSettings::NativeFormat);
        steamRoot = QDir::fromNativeSeparators(steam.value("SteamPath").toString());
        if (steamRoot.isEmpty())
            steamRoot = QDir::fromNativeSeparators(qEnvironmentVariable("ProgramFiles(x86)")) + "/Steam";
#endif
    }
    if (cacheRoot.isEmpty())
        cacheRoot = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/game-artwork/v1";
    readManifests();
}

GameArtwork::~GameArtwork()
{
    for (auto* reply : replies) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

bool GameArtwork::validCover(const QString& path, int minimumWidth)
{
    QFile file(path);
    if (file.size() <= 0 || file.size() > maximumBytes || !file.open(QIODevice::ReadOnly)) return false;
    QImageReader reader(&file);
    return coverSize(reader.size(), minimumWidth) && !reader.read().isNull();
}

void GameArtwork::readManifests()
{
    QStringList libraries{steamRoot};
    QFile libraryFile(steamRoot + "/steamapps/libraryfolders.vdf");
    if (libraryFile.open(QIODevice::ReadOnly)) {
        const QRegularExpression paths(R"rx("path"\s+"([^"]+)")rx", QRegularExpression::CaseInsensitiveOption);
        auto matches = paths.globalMatch(QString::fromUtf8(libraryFile.readAll()));
        while (matches.hasNext()) {
            QString path = matches.next().captured(1);
            path.replace("\\\\", "\\");
            libraries << QDir::fromNativeSeparators(path);
        }
    }
    libraries.removeDuplicates();
    const QRegularExpression names(R"rx("name"\s+"([^"]+)")rx", QRegularExpression::CaseInsensitiveOption);
    const QRegularExpression ids(R"(^appmanifest_(\d+)\.acf$)");
    for (const auto& library : libraries) {
        const QDir apps(library + "/steamapps");
        for (const auto& name : apps.entryList({"appmanifest_*.acf"}, QDir::Files)) {
            QFile manifest(apps.filePath(name));
            if (!manifest.open(QIODevice::ReadOnly)) continue;
            const auto match = names.match(QString::fromUtf8(manifest.readAll()));
            const auto id = ids.match(name);
            if (match.hasMatch() && id.hasMatch()) appIds.insert(key(match.captured(1)), id.captured(1));
        }
    }
    // 卸载后保留精确名称别名；不能用 contains 把续作、试玩版误认成另一款游戏。
    const QHash<QString, QString> aliases{
        {"counter-strike 2", "730"}, {"slay the spire 2", "2868840"},
        {"cyberpunk 2077", "1091500"}, {"赛博朋克 2077", "1091500"},
        {"black myth: wukong", "2358720"}, {"黑神话：悟空", "2358720"},
        {"crimson desert", "3321460"}, {"crimson desert enhanced", "3321460"},
        {"红色沙漠", "3321460"}, {"红色沙漠增强版", "3321460"}, {"红色沙漠 增强版", "3321460"},
        {"pubg: battlegrounds", "578080"}, {"pubg", "578080"}, {"绝地求生", "578080"}};
    for (auto it = aliases.cbegin(); it != aliases.cend(); ++it)
        if (!appIds.contains(it.key())) appIds.insert(it.key(), it.value());
}

QString GameArtwork::cachePath(const QString& appId) const
{
    return cacheRoot + '/' + appId + "-600x900.jpg";
}

QString GameArtwork::request(const QString& gameName)
{
    const QString gameKey = key(gameName);
    const QString appId = appIds.value(gameKey);
    if (appId.isEmpty()) return {};
    if (!resolved.contains(gameKey)) {
        QString path;
        if (validCover(cachePath(appId), 600)) path = cachePath(appId);
        else {
            const QDir library(steamRoot + "/appcache/librarycache");
            const QDir appCache(library.filePath(appId));
            const QStringList coverNames{"library_600x900_2x_schinese.jpg", "library_600x900_schinese.jpg",
                                         "library_600x900_2x.jpg", "library_600x900.jpg",
                                         "library_600x900_english.jpg", "library_capsule_schinese.jpg",
                                         "library_capsule.jpg", "library_capsule_english.jpg"};
            // 新版 Steam 在应用目录内按资源哈希存放竖版封面。
            QStringList folders{appCache.absolutePath()};
            static const QRegularExpression hashDirectory("^[a-fA-F0-9]{40}$");
            for (const auto& directory : appCache.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Time))
                if (hashDirectory.match(directory).hasMatch()) folders.append(appCache.filePath(directory));

            QStringList candidates;
            for (const auto& name : coverNames)
                for (const auto& folder : folders) candidates.append(QDir(folder).filePath(name));
            candidates.append(library.filePath(appId + "_library_600x900.jpg"));
            for (const int minimum : {600, 300}) {
                for (const auto& candidate : candidates)
                    if (validCover(candidate, minimum)) { path = candidate; break; }
                if (!path.isEmpty()) break;
            }
        }
        resolved.insert(gameKey, path);
    }
    const QString path = resolved.value(gameKey);
    if (path == cachePath(appId) || (!path.isEmpty() && validCover(path, 600))) return path;
    if (waiting.contains(appId)) {
        waiting[appId].insert(gameName);
    } else if (QDateTime::currentMSecsSinceEpoch() - attempted.value(appId) >= 10 * 60 * 1000) {
        attempted.insert(appId, QDateTime::currentMSecsSinceEpoch());
        waiting[appId].insert(gameName);
        queue << appId;
        pump();
    }
    return path;
}

void GameArtwork::pump()
{
    while (active < 2 && !queue.isEmpty()) {
        const QString appId = queue.takeFirst();
        ++active;
        download(appId, 0);
    }
}

void GameArtwork::download(const QString& appId, int variant)
{
    const QString suffix = variant == 0 ? "_schinese" : "";
    // Steam 的普通文件实际可能只有 300×450；_2x 才是原始 600×900 封面。
    const QUrl url("https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/"
                   + appId + "/library_600x900_2x" + suffix + ".jpg");
    QNetworkRequest request(url);
    request.setTransferTimeout(8000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    auto* reply = manager->get(request);
    replies.insert(reply);
    BoundedNetworkReply::guard(reply, maximumBytes);
    // transferTimeout 是无数据超时，另设总时限避免缓慢响应长期占用下载槽。
    QTimer::singleShot(8000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, appId, variant] {
        replies.remove(reply);
        QString path;
        const QByteArray bytes = reply->readAll();
        if (reply->error() == QNetworkReply::NoError
            && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200
            && !reply->property("responseTooLarge").toBool() && bytes.size() <= maximumBytes) {
            QBuffer buffer;
            buffer.setData(bytes); buffer.open(QIODevice::ReadOnly);
            QImageReader reader(&buffer);
            if (coverSize(reader.size(), 600) && !reader.read().isNull() && QDir().mkpath(cacheRoot)) {
                QSaveFile file(cachePath(appId));
                if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit())
                    path = cachePath(appId);
            }
        }
        if (path.isEmpty() && variant == 1)
            qWarning() << "GameArtwork: no HD cover for Steam app" << appId
                       << reply->errorString() << "HTTP"
                       << reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        reply->deleteLater();
        if (path.isEmpty() && variant == 0) { download(appId, 1); return; }
        complete(appId, path);
    });
}

void GameArtwork::complete(const QString& appId, const QString& path)
{
    const auto names = waiting.take(appId);
    --active;
    if (!path.isEmpty()) {
        for (const auto& name : names) {
            resolved.insert(key(name), path);
            if (artworkReady) artworkReady(name, path);
        }
    }
    pump();
}
