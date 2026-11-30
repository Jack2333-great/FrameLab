#include "core/NvidiaSettingsCache.h"
#include "core/DetailedGameSettings.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QTemporaryDir>
#include <iostream>

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);int failures=0;
    auto check=[&](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';if(!ok)++failures;};
    QTemporaryDir root;
    auto item=[](const QString& key,const QString& label,const QString& value,const QString& display){
        return QJsonObject{{"key",key},{"label",label},{"value",value},{"displayValue",display}};
    };
    QJsonObject payload{{"format","frame-lab-nvapp-cache-v1"},{"status","ready"},{"game","Apex Legends"},
        {"cacheTime","2026-10-30T05:43:30Z"},{"gameSettings",QJsonArray{
            item("Resolution","分辨率","1920x1080","1920x1080"),item("Display Mode","显示模式","Full-screen","全屏幕"),
            item("Model Detail","模型细节","Very High","非常高")}},
        {"driverSettings",QJsonArray{item("Vertical Sync","垂直同步","Use the 3D Application Setting","使用3D应用程序设置")}},
        {"watchPaths",QJsonArray{root.path(),QString("C:/not-the-cache/elsewhere")}}};
    auto result=NvidiaSettingsCache::parse(payload,root.path());
    check(result.details.value("模型细节")=="非常高" && result.fields.value("resolution")=="1920x1080"
        && !result.fields.contains("preset"),"current detailed values retained without inventing an overall preset");
    const auto raw=DetailedGameSettings::raw(result.details);
    check(raw.size()==3 && raw.value("Model Detail")=="Very High" && !raw.contains("Vertical Sync")
        && result.details.contains("驱动 · 垂直同步"),"driver overrides and translations stay outside canonical game configuration");
    check(result.watchPaths.isEmpty(),"outside cache watch paths and root-only paths are ignored");
    auto old=result.details;result.details["@cacheTime"]="later";
    check(DetailedGameSettings::raw(result.details)==DetailedGameSettings::raw(old),"cache refresh time does not change configuration identity");
    auto borderless=payload;auto rows=payload["gameSettings"].toArray();
    rows[1]=item("Display Mode","显示模式","Borderless Windowed","无边框窗口化");borderless["gameSettings"]=rows;
    check(!NvidiaSettingsCache::parse(borderless,root.path()).fields.contains("resolution"),
        "borderless cache keeps the saved size as detail instead of claiming actual output resolution");
    rows.append(rows.first());borderless["gameSettings"]=rows;
    check(NvidiaSettingsCache::parse(borderless,root.path()).details.isEmpty(),"duplicate current options cannot silently overwrite each other");
    auto unavailable=payload;unavailable["status"]="unavailable";
    check(NvidiaSettingsCache::parse(unavailable,root.path()).details.isEmpty(),"missing current data falls back cleanly");
    return failures?1:0;
}
