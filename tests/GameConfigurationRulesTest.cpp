#include "core/GameConfigurationRules.h"
#include "core/BenchmarkJsonExporter.h"
#include "core/BenchmarkJsonLoader.h"
#include "core/BenchmarkSessionComparator.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QStandardPaths>
#include <iostream>

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);QStandardPaths::setTestModeEnabled(true);int failures=0;
    auto check=[&](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';if(!ok)++failures;};
    auto bytes=[](const QJsonObject& object){return QJsonDocument(object).toJson();};
    auto write=[](const QString& path,const QByteArray& data){
        QDir().mkpath(QFileInfo(path).absolutePath());QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data)==data.size();
    };
    QJsonObject validated;QString error;
    auto builtin=GameConfigurationRules::builtinCatalog();
    check(GameConfigurationRules::validateCatalog(bytes(builtin),validated,error),"embedded catalog validates");
    QTemporaryDir temp;const auto catalog=temp.filePath("rules/catalog.json"),source=temp.filePath("update.json");
    QJsonObject rule{{"id","sample-game"},{"game","规则新增游戏"},{"executables",QJsonArray{"sample.exe"}},{"priority",90},
        {"parser",QJsonObject{{"format","json"}}},
        {"locations",QJsonArray{QJsonObject{{"root","localAppData"},{"path","Sample/options.json"}}}},
        {"outputs",QJsonArray{
            QJsonObject{{"kind","resolution"},{"x","video/width"},{"y","video/height"},{"field","resolution"}},
            QJsonObject{{"kind","enum"},{"key","video/quality"},{"field","preset"},{"values",QJsonObject{{"2","高"},{"3","极高"}}}},
            QJsonObject{{"kind","integer"},{"key","video/detail"},{"label","细节"},{"min",0},{"max",9},{"values",QJsonObject{{"1","低"}}}}
        }}};
    QJsonObject update{{"schemaVersion",1},{"revision",2},{"rules",QJsonArray{rule}}};
    const QByteArray config=R"({"video":{"width":1920,"height":1080,"quality":2,"detail":7},"account":"private-token"})";
    const auto configPath=temp.filePath("local/Sample/options.json");
    write(configPath,config);write(source,bytes(update));
    check(GameConfigurationRules::importCatalog(source,error,catalog),"independent catalog imports atomically");
    GameConfigurationContext context{temp.filePath("sample.exe"),temp.filePath("local"),temp.path(),{},temp.filePath("steam"),0};
    auto result=GameConfigurationRules::detect(context,catalog);
    check(result.ruleId=="sample-game" && result.ruleVersion=="2" && result.fields.value("resolution")=="1920x1080"
        && result.fields.value("preset")=="高","new JSON game works without a C++ adapter");
    check(result.details.value("细节")=="配置值 7（未映射）" && !result.details.values().contains("private-token")
        && result.details.value("规则库版本")=="2","unknown enum remains explicit and private fields stay out");
    check(result.watchPaths.contains(catalog) && result.watchPaths.contains(configPath),"rules and source both watched");
    auto frozen=result;
    update["revision"]=3;auto outputs=rule["outputs"].toArray();auto preset=outputs[1].toObject();
    preset["values"]=QJsonObject{{"2","已更新高"}};outputs[1]=preset;rule["outputs"]=outputs;update["rules"]=QJsonArray{rule};
    write(source,bytes(update));const bool updatedRules=GameConfigurationRules::importCatalog(source,error,catalog);
    if(!updatedRules)std::cout<<"Import error: "<<error.toStdString()<<'\n';
    check(updatedRules,"higher revision imports");
    result=GameConfigurationRules::detect(context,catalog);
    check(result.fields.value("preset")=="已更新高" && frozen.fields.value("preset")=="高","rules update independently of frozen result");
    check(!GameConfigurationRules::importCatalog(source,error,catalog),"equal revision rejected");
    QFile saved(catalog);saved.open(QIODevice::ReadOnly);const auto before=saved.readAll();saved.close();
    update["revision"]=4;auto bad=rule;bad["locations"]=QJsonArray{QJsonObject{{"root","localAppData"},{"path","../secret.ini"}}};update["rules"]=QJsonArray{bad};
    write(source,bytes(update));check(!GameConfigurationRules::importCatalog(source,error,catalog),"path traversal rejected");
    saved.open(QIODevice::ReadOnly);check(saved.readAll()==before,"failed import preserves previous bytes");saved.close();
    for(const auto& path:QStringList{"C:/secret.ini","folder\\secret.ini","/secret.ini","folder/{user}x/a","x/\n/a"}) {
        bad=rule;bad["locations"]=QJsonArray{QJsonObject{{"root","home"},{"path",path}}};
        update["rules"]=QJsonArray{bad};check(!GameConfigurationRules::validateCatalog(bytes(update),validated,error),"unsafe path rejected");
    }
    bad=rule;bad["command"]="cmd.exe";update["rules"]=QJsonArray{bad};
    check(!GameConfigurationRules::validateCatalog(bytes(update),validated,error),"executable instructions rejected");
    bad=rule;bad["parser"]=QJsonObject{{"format","lua"}};update["rules"]=QJsonArray{bad};
    check(!GameConfigurationRules::validateCatalog(bytes(update),validated,error),"unknown parser rejected");
    update["rules"]=QJsonArray{rule,rule};
    check(!GameConfigurationRules::validateCatalog(bytes(update),validated,error),"duplicate rule IDs rejected");
    check(!GameConfigurationRules::validateCatalog("{\"schemaVersion\":1,\"schemaVersion\":1,\"revision\":4,\"rules\":[]}",validated,error),"duplicate JSON members rejected");
    check(!GameConfigurationRules::validateCatalog(QByteArray(1024*1024+1,' '),validated,error),"oversized catalog rejected");
    update["rules"]=QJsonArray{builtin["rules"].toArray().first()};write(source,bytes(update));
    check(!GameConfigurationRules::importCatalog(source,error,catalog),"update cannot silently drop custom games");
    write(catalog,"broken JSON");
    result=GameConfigurationRules::detect(context,catalog);
    check(result.ruleOrigin=="内置" && !result.notes.isEmpty() && !result.fields.contains("preset"),"corrupt external catalog falls back");
    write(catalog,before);
    write(configPath,R"({"video":{"width":1920,"width":2560,"height":1080}})");
    check(!GameConfigurationRules::detect(context,catalog).fields.contains("resolution"),"ambiguous JSON duplicate rejected");
    write(configPath,config);
    QFile readback(configPath);readback.open(QIODevice::ReadOnly);check(readback.readAll()==config,"source never rewritten");readback.close();

    // 同一通用引擎接受 INI 段别名和嵌套 KeyValues，无新增游戏分支。
    auto parserRule=rule;parserRule["id"]="nested";parserRule["executables"]=QJsonArray{"nested.exe"};
    parserRule["locations"]=QJsonArray{QJsonObject{{"root","executableDirectory"},{"path","settings.cfg"}}};
    parserRule["parser"]=QJsonObject{{"format","keyvalues"},{"root","Root"}};
    parserRule["outputs"]=QJsonArray{QJsonObject{{"kind","resolution"},{"x","video/x"},{"y","video/y"},{"field","resolution"}}};
    update["rules"]=QJsonArray{rule,parserRule};update["revision"]=4;write(source,bytes(update));
    check(GameConfigurationRules::importCatalog(source,error,catalog),"nested parser rule imports");
    context.executable=temp.filePath("nested.exe");write(temp.filePath("settings.cfg"),R"("Root" { "video" { "x" "2560" "y" "1440" } })");
    check(GameConfigurationRules::detect(context,catalog).fields.value("resolution")=="2560x1440","nested KeyValues supported");
    parserRule["parser"]=QJsonObject{{"format","ini"},{"sections",QJsonObject{{"video",QJsonObject{{"exact","Graphics"}}}}}};
    update["rules"]=QJsonArray{rule,parserRule};update["revision"]=5;write(source,bytes(update));
    check(GameConfigurationRules::importCatalog(source,error,catalog),"INI parser rule imports");
    write(temp.filePath("settings.cfg"),"[Graphics]\nx=3840\ny=2160\n");
    check(GameConfigurationRules::detect(context,catalog).fields.value("resolution")=="3840x2160","INI aliases supported");
    auto duplicate=parserRule;duplicate["id"]="competing";update["rules"]=QJsonArray{rule,parserRule,duplicate};update["revision"]=6;
    write(source,bytes(update));check(GameConfigurationRules::importCatalog(source,error,catalog),"competing rule catalog valid");
    check(GameConfigurationRules::detect(context,catalog).files.isEmpty(),"equal priority ambiguity never guessed");
    auto slay=GameConfigurationDetector::parseSlayTheSpire2(R"({"fullscreen":"false","window_size":{"X":1920,"Y":1080}})");
    check(slay.fields.isEmpty(),"boolean conditions require actual JSON booleans");
    return failures?1:0;
}
