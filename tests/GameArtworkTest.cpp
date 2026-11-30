#include "ui/GameArtwork.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <cstring>
#include <iostream>

namespace {
QByteArray jpeg(int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(QColor("#7755aa"));
    QByteArray bytes;
    QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG");
    return bytes;
}
void write(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.open(QIODevice::WriteOnly)) file.write(bytes);
}
class Reply : public QNetworkReply
{
public:
    Reply(const QNetworkRequest& request, const QByteArray& bytes, int status, QObject* parent)
        : QNetworkReply(parent), data(bytes)
    {
        setRequest(request); setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        open(QIODevice::ReadOnly);
        QTimer::singleShot(0, this, [this, status] {
            if (isFinished()) return;
            emit readyRead();
            if (isFinished()) return;
            if (status != 200) setError(ContentNotFoundError, "fixture missing");
            setFinished(true); emit finished();
        });
    }
    void abort() override
    {
        if (isFinished()) return;
        setError(OperationCanceledError, "fixture cancelled");
        setFinished(true); emit finished();
    }
    qint64 bytesAvailable() const override { return data.size() - position + QIODevice::bytesAvailable(); }
protected:
    qint64 readData(char* target, qint64 maximum) override
    {
        const auto count = qMin(maximum, data.size() - position);
        if (!count) return -1;
        std::memcpy(target, data.constData() + position, size_t(count));
        position += count; return count;
    }
private:
    QByteArray data;
    qint64 position = 0;
};
class Network : public QNetworkAccessManager
{
public:
    struct Response { QByteArray data; int status = 200; };
    QList<Response> responses;
    QList<QUrl> urls;
    QPointer<Reply> last;
protected:
    QNetworkReply* createRequest(Operation, const QNetworkRequest& request, QIODevice*) override
    {
        urls << request.url();
        const auto response = responses.isEmpty() ? Response{"missing", 404} : responses.takeFirst();
        last = new Reply(request, response.data, response.status, this);
        return last;
    }
};
void drain()
{
    QElapsedTimer timer; timer.start();
    while (timer.elapsed() < 60) { QCoreApplication::processEvents(); QThread::msleep(1); }
}
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const int liveFlag = app.arguments().indexOf("--live");
    if (liveFlag >= 0) {
        app.setApplicationName("QtRealtimePerformanceMonitor");
        QStringList names = app.arguments().mid(liveFlag + 1);
        if (names.isEmpty()) names = {"Counter-Strike 2", "Slay the Spire 2"};
        GameArtwork live;
        QEventLoop loop;
        int received = 0;
        live.artworkReady = [&](const QString& name, const QString& path) {
            std::cout << name.toStdString() << " HD=" << GameArtwork::validCover(path,600)
                      << " " << path.toStdString() << std::endl;
            if (++received == names.size()) loop.quit();
        };
        for (const auto& name : names) {
            const auto path = live.request(name);
            std::cout << "Initial " << name.toStdString() << " " << path.toStdString() << std::endl;
            if (GameArtwork::validCover(path,600)) ++received;
        }
        if (received < names.size()) { QTimer::singleShot(18000,&loop,&QEventLoop::quit); loop.exec(); }
        return received == names.size() ? 0 : 1;
    }
    QTemporaryDir temp;
    int failures = 0;
    auto check = [&](bool condition, const char* text) {
        std::cout << (condition ? "PASS " : "FAIL ") << text << '\n';
        if (!condition) ++failures;
    };
    if (!temp.isValid()) return 1;
    const QString steam = temp.path() + "/steam", cache = temp.path() + "/covers";
    const QString library = temp.path() + "/library";
    write(steam + "/steamapps/libraryfolders.vdf", ("\"path\" \"" + library + "\"").toUtf8());
    write(library + "/steamapps/appmanifest_123.acf", "\"name\" \"Fixture Game\"");
    const QString local = steam + "/appcache/librarycache/123/library_600x900_schinese.jpg";
    write(steam + "/appcache/librarycache/123/000-icon.jpg", jpeg(32,32));
    write(steam + "/appcache/librarycache/123/library_hero_blur.jpg", jpeg(192,62));
    write(local, jpeg(300,450));
    const QByteArray hd = jpeg(600,900);
    Network network; network.responses = {{"missing",404},{hd,200}};
    GameArtwork artwork(nullptr, cache, steam, &network);
    int delivered = 0;
    artwork.artworkReady = [&](const QString& name, const QString& path) {
        if (name == " Fixture Game " && GameArtwork::validCover(path,600)) ++delivered;
    };
    check(artwork.request(" Fixture Game ") == local, "library manifest match chooses cover instead of 32px icon or blurred hero");
    artwork.request(" Fixture Game ");
    check(network.urls.size() == 1, "repeated history updates share an in-flight download");
    drain();
    const QString downloaded = artwork.request("Fixture Game");
    check(network.urls.size() == 2 && network.urls[0].path().endsWith("_schinese.jpg")
          && network.urls[1].path().endsWith("library_600x900_2x.jpg"), "localized cover falls back to official generic HD cover");
    check(delivered == 1 && GameArtwork::validCover(downloaded,600), "decoded 600x900 cover saved atomically and delivered");
    Network offline;
    GameArtwork cached(nullptr, cache, steam, &offline);
    check(cached.request("Fixture Game") == downloaded && offline.urls.isEmpty(), "persistent HD cache works offline without another request");
    write(cache + "/730-600x900.jpg", hd);
    check(cached.request("Counter-Strike 2") == cached.request("反恐精英：全球攻势")
          && !cached.request("CS2").isEmpty(), "CS2 aliases share one cover");
    check(cached.request("Cyberpunk 2077 Benchmark Fan Mod").isEmpty() && offline.urls.isEmpty(), "unknown names never use a substring match or unrelated artwork");
    const QString crimsonLocal = steam + "/appcache/librarycache/3321460/0123456789abcdef0123456789abcdef01234567/library_capsule_schinese.jpg";
    write(library + "/steamapps/appmanifest_3321460.acf", "\"name\" \"Crimson Desert Enhanced\"");
    write(crimsonLocal, jpeg(300,450));
    Network crimsonNetwork; crimsonNetwork.responses = {{"missing",404},{hd,200}};
    GameArtwork crimson(nullptr, cache, steam, &crimsonNetwork);
    check(crimson.request("Crimson Desert") == crimsonLocal && crimson.request("红色沙漠增强版") == crimsonLocal
          && crimsonNetwork.urls.size() == 1, "old report names and enhanced aliases find the hashed Steam cover offline");
    drain();
    check(crimson.request("Crimson Desert Enhanced") == cache + "/3321460-600x900.jpg"
          && GameArtwork::validCover(crimson.request("红色沙漠"),600), "all Crimson Desert names share the official HD cache");
    write(cache + "/bad.jpg", "<html>not an image</html>");
    check(!GameArtwork::validCover(cache + "/bad.jpg"), "HTML rejected as an image");
    check(!GameArtwork::validCover(steam + "/appcache/librarycache/123/000-icon.jpg"), "32px image cannot qualify as a cover");
    Network broken; broken.responses = {{"<html>error</html>",200},{jpeg(32,32),200}};
    GameArtwork fallback(nullptr, temp.path()+"/broken", steam, &broken);
    int wrongUpdates = 0; fallback.artworkReady = [&](const QString&, const QString&) { ++wrongUpdates; };
    fallback.request("Fixture Game"); drain();
    check(fallback.request("Fixture Game") == local && wrongUpdates == 0 && broken.urls.size() == 2,
          "invalid network images keep local cover and back off across refreshes");
    Network oversized; oversized.responses = {{QByteArray(4*1024*1024+1,'x'),200},{hd,200}};
    GameArtwork bounded(nullptr, temp.path()+"/bounded", steam, &oversized);
    bounded.request("Fixture Game"); drain();
    check(GameArtwork::validCover(bounded.request("Fixture Game"),600), "oversized response aborted and valid fallback still completes");
    Network cancelled;
    auto* closing = new GameArtwork(nullptr, temp.path()+"/closing", steam, &cancelled);
    closing->request("Fixture Game");
    const auto reply = cancelled.last;
    delete closing;
    check(reply && reply->isFinished() && reply->error() == QNetworkReply::OperationCanceledError,
          "closing homepage cancels download without invoking a dead model");
    drain();
    return failures ? 1 : 0;
}
