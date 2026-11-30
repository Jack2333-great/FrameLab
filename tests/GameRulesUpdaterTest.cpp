#include "core/GameRulesUpdater.h"
#include "core/GameConfigurationRules.h"
#include <QCoreApplication>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QElapsedTimer>
#include <QThread>
#include <QJsonArray>
#include <QJsonDocument>
#include <iostream>
#include <functional>

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);QTemporaryDir temp;int failures=0;
    auto check=[&](bool ok,const char* text){std::cout<<(ok?"PASS ":"FAIL ")<<text<<std::endl;failures+=!ok;};
    auto wait=[&](const std::function<bool()>& ready,int timeout=7000){QElapsedTimer t;t.start();while(!ready() && t.elapsed()<timeout){app.processEvents();QThread::msleep(5);}return ready();};
    auto catalog=GameConfigurationRules::builtinCatalog();catalog["revision"]=2;
    auto rules=catalog["rules"].toArray();
    rules.append(QJsonObject{{"id","background-test"},{"game","Automatic rules game"},{"executables",QJsonArray{"rules-game.exe"}},{"priority",99},
        {"parser",QJsonObject{{"format","json"}}},{"locations",QJsonArray{QJsonObject{{"root","localAppData"},{"path","Example/settings.json"}}}},
        {"outputs",QJsonArray{QJsonObject{{"kind","integer"},{"key","shadow"},{"label","阴影"},{"min",0},{"max",10}}}}});
    catalog["rules"]=rules;
    QByteArray body=QJsonDocument(catalog).toJson(),lastRequest;int status=200,requests=0;
    QTcpServer server;check(server.listen(QHostAddress::LocalHost,0),"isolated loopback rule service starts");
    QObject::connect(&server,&QTcpServer::newConnection,&server,[&] {
        while(server.hasPendingConnections()) {
            auto* socket=server.nextPendingConnection();
            QObject::connect(socket,&QTcpSocket::readyRead,socket,[&,socket] {
                auto request=socket->property("request").toByteArray()+socket->readAll();socket->setProperty("request",request);
                if(!request.contains("\r\n\r\n"))return;
                lastRequest=request;++requests;
                const auto data=status==304?QByteArray():body;
                QByteArray response="HTTP/1.1 "+QByteArray::number(status)+" Result\r\nContent-Type: application/json\r\nETag: \"rules-fixture\"\r\nConnection: close\r\nContent-Length: "+QByteArray::number(data.size())+"\r\n\r\n"+data;
                socket->write(response);socket->disconnectFromHost();
            });
            QObject::connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
        }
    });
    const auto path=temp.filePath("game-rules/catalog.json");
    GameRulesUpdater updater(path);int checks=0;bool installed=false;
    QObject::connect(&updater,&GameRulesUpdater::checked,&app,[&](bool changed,const QString&){++checks;installed=changed;});
    updater.startForService(QUrl(QString("http://127.0.0.1:%1/api/v1/game-config/rules").arg(server.serverPort())));
    check(wait([&]{return checks==1;}) && installed && GameConfigurationRules::revision(path)==2,"startup automatically downloads and atomically activates newer rules");
    QDir().mkpath(temp.filePath("Example"));QFile config(temp.filePath("Example/settings.json"));config.open(QIODevice::WriteOnly);config.write("{\"shadow\":3}");config.close();
    GameConfigurationContext context;context.executable=temp.filePath("rules-game.exe");context.localAppData=temp.path();
    auto detected=GameConfigurationRules::detect(context,path);
    check(detected.fields.value("game")=="Automatic rules game" && detected.details.value("阴影").contains('3'),"new game becomes readable without rebuilding the client or importing files");
    status=304;updater.checkNow();
    check(wait([&]{return checks==2;}) && !installed && lastRequest.contains("If-None-Match: \"rules-fixture\""),"conditional update accepts304 and keeps current catalog");
    QFile::remove(path);status=200;updater.checkNow();
    check(wait([&]{return checks==3;}) && installed && !lastRequest.contains("If-None-Match"),"deleted catalog is restored despite previous ETag");
    catalog["revision"]=3;rules[0]=QJsonObject{{"id","bad"},{"command","do-not-execute"}};catalog["rules"]=rules;body=QJsonDocument(catalog).toJson();updater.checkNow();
    check(wait([&]{return checks==4;}) && !installed && GameConfigurationRules::revision(path)==2,"invalid declarative update leaves last working rules intact");
    body=QByteArray(1024*1024+10,'x');updater.checkNow();
    check(wait([&]{return checks==5;}) && !installed && GameConfigurationRules::revision(path)==2,"oversized response is bounded and never replaces current rules");
    check(GameRulesUpdater::rulesUrl(QUrl("http://public.example/api")).isEmpty()
        && GameRulesUpdater::rulesUrl(QUrl("https://user:password@example.test/api")).isEmpty(),"release rule transport requires configured HTTPS or loopback");
    server.close();updater.checkNow();
    check(wait([&]{return checks==6;}) && !installed && GameConfigurationRules::revision(path)==2,"offline service retains a usable local rule library");
    return failures?1:0;
}
