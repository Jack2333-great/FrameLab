#include "core/MySqlHistoryRepository.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/benchmarkanalyzer.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QSqlQuery>
#include <QSqlError>
#include <iostream>

// 真实连接测试只使用验证表；不删除或修改正式历史及其他数据库。
BenchmarkSession mysqlFixture(const QString& game, int day, double time)
{
    BenchmarkSession s;
    s.gameName = game; s.resolution = "1920x1080"; s.graphicsPreset = "High";
    s.cpuName = "验证 CPU"; s.gpuName = "验证 GPU";
    s.rayTracingKnown = false; s.rayTracingPreset = "Unknown";
    s.upscalingMethod = "Off"; s.upscalingQualityMode = "Off";
    s.testTime = QDateTime::fromString(QString("2026-09-%1T12:00:00.123Z").arg(day),Qt::ISODateWithMs);
    s.frames = {{0,time},{1,time+1}};
    s.result = BenchmarkAnalyzer().analyze(s.frames);
    return s;
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc,argv);
    app.setApplicationName("QtRealtimePerformanceMonitor");
    int failures = 0;
    auto check = [&](bool ok, const char* label) {
        std::cout << (ok ? "PASS " : "FAIL ") << label << '\n';
        if (!ok) ++failures;
    };
    MySqlConnectionSettings settings;
    if (!MySqlConnectionSettings::loadProtected(settings)) {
        std::cerr << "FAIL protected project credentials unavailable\n"; return 1;
    }
    QTemporaryDir temporary;
    QString error;
    const QString path = temporary.filePath("credentials.dat");
    check(settings.saveProtected(&error,path),"DPAPI encrypted save");
    QFile encoded(path);
    check(encoded.open(QIODevice::ReadOnly),"encrypted file readable");
    const auto bytes = encoded.readAll(); encoded.close();
    check(!bytes.contains(settings.password.toUtf8()),"no plaintext password on disk");
    MySqlConnectionSettings decoded;
    check(MySqlConnectionSettings::loadProtected(decoded,path) && decoded.password == settings.password
          && decoded.user == settings.user && decoded.database == "frame_lab", "DPAPI roundtrip");
    auto root = settings; root.user = "root";
    check(!root.saveProtected(&error,temporary.filePath("root.dat")) && !error.isEmpty(),"root persistence refused");
    auto invalidSettings = settings; invalidSettings.port = 0;
    check(!invalidSettings.saveProtected(&error,path),"invalid port rejected before overwrite");
    QFile broken(temporary.filePath("broken.dat"));
    check(broken.open(QIODevice::WriteOnly) && broken.write("broken") == 6,"corrupt encrypted fixture"); broken.close();
    check(!MySqlConnectionSettings::loadProtected(decoded,broken.fileName()) && decoded.user == settings.user,
          "bad encrypted settings preserve caller output");
    {
        auto db = QSqlDatabase::addDatabase("QMYSQL","validation-control");
        db.setHostName(settings.host); db.setPort(settings.port); db.setDatabaseName("frame_lab");
        if (!db.open(settings.user,settings.password)) { std::cerr << "FAIL validation login\n"; return 1; }
        QSqlQuery q(db);
        check(q.exec("DELETE FROM frame_sessions_validation"),"clean dedicated validation table");
        // 只读核对授权；不靠实际创建其他库来探测权限。
        check(q.exec("SHOW GRANTS"),"read scoped account grants");
        bool restricted = true, sawTableGrant = false;
        while(q.next()) {
            const auto grant = q.value(0).toString();
            if (grant.startsWith("GRANT USAGE ON *.*")) continue;
            sawTableGrant = true;
            restricted &= !grant.contains("ALL PRIVILEGES") && !grant.contains("CREATE")
                && !grant.contains("DROP") && !grant.contains("GRANT OPTION")
                && grant.contains("`frame_lab`.`frame_sessions");
        }
        check(restricted && sawTableGrant,"app account has only project table privileges");
        MySqlHistoryRepository repository(true);
        check(repository.open(settings,&error),"actual repository connection");
        auto old = mysqlFixture(" 测试游戏 ' ; -- 🎮 ",10,20);
        auto last = mysqlFixture("测试游戏 ' ; -- 🎮",11,10);
        auto current = mysqlFixture("测试游戏 ' ; -- 🎮",12,8);
        auto future = mysqlFixture(current.gameName,13,5);
        auto other = mysqlFixture("其他游戏",11,1);
        check(repository.save(old) && repository.save(last) && repository.save(current)
              && repository.save(future) && repository.save(other),"bound Unicode and quoted values save");
        check(repository.save(last) && q.exec("SELECT COUNT(*) FROM frame_sessions_validation")
              && q.next() && q.value(0).toInt() == 5,"duplicate save idempotent");
        q.finish();
        auto history = repository.previous(current);
        check(history.size() == 2 && history.front().testTime == last.testTime,"same game earlier only newest first");
        check(history.size() == 2 && BenchmarkHistoryStore::fingerprint(history.back()) == BenchmarkHistoryStore::fingerprint(old)
              && !history.back().rayTracingKnown,"full JSON roundtrip includes metadata frames results milliseconds");
        auto bad = current; bad.result.frameCount = 999;
        check(!repository.save(bad,&error) && !error.isEmpty(),"invalid result rejected");
        bad = current; bad.frames.clear(); check(!repository.save(bad),"zero frame rejected");
        bad = current; bad.gameName = "Unknown";
        check(!repository.save(bad) && repository.previous(bad).empty(),"unknown game excluded");
        repository.close(); check(!repository.save(current,&error),"closed connection cannot save");
        check(repository.open(settings) && repository.previous(current).size() == 2,"reopen preserves records");
        q.prepare("UPDATE frame_sessions_validation SET payload='{}' WHERE id=?");
        q.addBindValue(BenchmarkHistoryStore::fingerprint(old));
        check(q.exec(),"corrupt valid JSON payload fixture"); q.finish();
        QStringList warnings;
        check(repository.previous(current,&warnings).size() == 1 && warnings.size() == 1,"inconsistent row skipped with warning");
        check(repository.all(&warnings).size()==4 && warnings.size()==1,"all-game browser skips corrupt SQL payload");
        auto wrong = settings; wrong.password = "intentionally-wrong-test-password";
        MySqlHistoryRepository rejected(true);
        check(!rejected.open(wrong,&error) && !error.contains(wrong.password)
              && !error.contains(settings.password),"authentication failure redacts secrets");
        check(repository.isOpen(),"bad second connection does not break first");
        check(rejected.all(&warnings).empty() && !warnings.isEmpty(),"offline browser repository reports warning");
        check(q.exec("DELETE FROM frame_sessions_validation"),"validation rows removed after test");
        q.finish(); repository.close(); db.close();
    }
    QSqlDatabase::removeDatabase("validation-control");
    return failures ? 1 : 0;
}
