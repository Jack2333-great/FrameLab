#include "ui/QuickHomeSnapshot.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <iostream>

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    QTemporaryDir temporary;
    int failures = 0;
    auto check = [&failures](bool condition, const char* description) {
        std::cout << (condition ? "PASS " : "FAIL ") << description << '\n';
        if (!condition) ++failures;
    };
    check(temporary.isValid(), "isolated snapshot directory created");
    if (!temporary.isValid()) return 1;

    // 注入临时目录，绝不读取或改写用户正式 SQLite 和上传回执。
    QuickHomeSnapshot snapshot(nullptr, temporary.path());
    snapshot.refreshHistory();
    check(snapshot.testCount() == 0 && snapshot.gameCount() == 0,
          "missing history is an empty real state");

    QDir().mkpath(temporary.path() + "/history");
    const QString databasePath = temporary.path() + "/history/frame-lab.sqlite";
    {
        QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", "quick-snapshot-fixture");
        database.setDatabaseName(databasePath);
        check(database.open(), "fixture SQLite opened");
        QSqlQuery query(database);
        check(query.exec("CREATE TABLE benchmark_sessions(id TEXT PRIMARY KEY, test_time_ms INTEGER, payload BLOB)"),
              "fixture schema created");
        auto insert = [&](const QString& id, const QString& name, const QString& source, bool imported, int time) {
            QJsonObject format{{"dataSource", source}, {"importedRecord", imported}};
            QJsonObject session{{"gameName", name}, {"testTime", "2026-09-28T12:00:00.000"}};
            QJsonObject result{{"averageFps", 78.5}};
            const QByteArray payload = QJsonDocument(QJsonObject{
                {"format", format}, {"session", session}, {"result", result}}).toJson();
            QSqlQuery write(database);
            write.prepare("INSERT INTO benchmark_sessions(id,test_time_ms,payload) VALUES(?,?,?)");
            write.addBindValue(id); write.addBindValue(time); write.addBindValue(payload);
            return write.exec();
        };
        check(insert("a", "Game A", "presentmon", false, 4)
              && insert("b", "game a", "presentmon", false, 3)
              && insert("c", "Game B", "development-simulation", false, 2)
              && insert("d", "Game C", "presentmon", true, 1),
              "fixture history rows inserted");
        database.close();
    }
    QSqlDatabase::removeDatabase("quick-snapshot-fixture");

    snapshot.refreshHistory();
    check(snapshot.testCount() == 3, "only non-imported native sessions counted");
    check(snapshot.gameCount() == 2 && snapshot.gameRows().size() == 2,
          "case-insensitive distinct games and star rows");
    check(snapshot.gameRows().first().toMap().value("name").toString() == "Game A",
          "latest game shown first");
    snapshot.refreshHistory();
    check(snapshot.testCount() == 3, "refresh is idempotent");
    return failures ? 1 : 0;
}
