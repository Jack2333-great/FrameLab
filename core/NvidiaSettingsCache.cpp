#include "NvidiaSettingsCache.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace {
constexpr int MaximumOutput=256*1024;
bool text(const QJsonValue& value,int maximum)
{
    return value.isString() && !value.toString().isEmpty() && value.toString().size()<=maximum
        && !value.toString().contains(QChar::Null);
}
QString pathKey(const QString& path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path)).toCaseFolded();
}
}
QString NvidiaSettingsCache::bridgePath()
{
    return QCoreApplication::applicationDirPath()+"/nvapp/FrameLabNvidiaSettingsBridge/FrameLabNvidiaSettingsBridge.exe";
}
DetectedGameConfiguration NvidiaSettingsCache::parse(const QJsonObject& response,const QString& root)
{
    DetectedGameConfiguration result;
    if(response["format"]!="frame-lab-nvapp-cache-v1" || response["status"]!="ready"
        || !text(response["game"],160) || !response["gameSettings"].isArray())return result;
    const auto rows=response["gameSettings"].toArray();
    if(rows.isEmpty() || rows.size()>128)return result;
    QSet<QString> names,labels;
    for(const auto& value:rows) {
        const auto row=value.toObject();
        if(!text(row["key"],160) || !text(row["label"],160) || !text(row["value"],512)
            || !text(row["displayValue"],512) || names.contains(row["key"].toString()))return {};
        const auto key=row["key"].toString();auto label=row["label"].toString();
        // 缓存标签不能覆盖溯源字段，也不能使两个图形选项在 QMap 中互相覆盖。
        if(label.startsWith('@') || QStringList{"来源文件","读取时间","识别规则","规则库版本"}.contains(label))label=key;
        if(labels.contains(label))label+=" · "+key;
        names.insert(key);labels.insert(label);
        result.details["@game/"+key]=row["value"].toString();
        result.details[label]=row["displayValue"].toString();
    }
    const auto drivers=response["driverSettings"].toArray();
    if(drivers.size()>64)return {};
    for(const auto& value:drivers) {
        const auto row=value.toObject();
        if(text(row["label"],160) && text(row["displayValue"],512))
            result.details["驱动 · "+row["label"].toString()]=row["displayValue"].toString();
    }
    result.fields["game"]=response["game"].toString();
    const auto resolution=result.details.value("@game/Resolution");
    const auto mode=result.details.value("@game/Display Mode").toLower();
    // 无边框模式的保存尺寸不一定是实际输出尺寸，只在明确全屏/窗口时补充公共字段。
    if((mode=="full-screen" || mode=="fullscreen" || mode=="windowed")
        && QRegularExpression("^[0-9]{3,5}x[0-9]{3,5}$").match(resolution).hasMatch())
        result.fields["resolution"]=resolution;
    result.ruleId="nvidia-app-cache";result.ruleOrigin="NVIDIA App";result.ruleVersion="1";
    result.details["@source"]="NVIDIA App 本地缓存";
    if(text(response["cacheTime"],80))result.details["@cacheTime"]=response["cacheTime"].toString();
    // 只允许观察 NvApp 根目录内真实存在的路径；绝不把缓存内容变成任意路径观察器。
    const auto base=QFileInfo(root).canonicalFilePath();
    for(const auto& item:response["watchPaths"].toArray()) {
        const auto file=QFileInfo(item.toString()).canonicalFilePath();
        if(!base.isEmpty() && file.startsWith(base+'/',Qt::CaseInsensitive))result.watchPaths<<file;
    }
    result.watchPaths.removeDuplicates();
    result.files<<"NVIDIA-App-cache";
    result.notes<<"读取 NVIDIA App 缓存的当前设置；缓存更新取决于 NVIDIA App，不代表游戏实时应用状态";
    return result;
}
DetectedGameConfiguration NvidiaSettingsCache::detect(const QString& executable,const QString& localAppData)
{
    DetectedGameConfiguration result;
    const auto root=QDir(localAppData).filePath("NVIDIA Corporation/NVIDIA app");
    const auto catalogPath=QDir(root).filePath("NvBackend/ApplicationStorage.json");
    QFile file(catalogPath);
    if(executable.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size()>4*1024*1024)return result;
    result.watchPaths<<catalogPath;
    const auto cacheDirectory=QDir(root).filePath("CefCache/Default/IndexedDB/https_nvfile_0.indexeddb.leveldb");
    if(QDir(cacheDirectory).exists()) {
        result.watchPaths<<cacheDirectory;
        const auto logs=QDir(cacheDirectory).entryList({"*.log"},QDir::Files);
        for(const auto& log:logs.mid(0,32))result.watchPaths<<QDir(cacheDirectory).filePath(log);
    }
    const auto applications=QJsonDocument::fromJson(file.readAll()).object()["Applications"].toArray();
    int matches=0,installMatches=0,longest=0;
    for(const auto& value:applications) {
        bool matched=false;
        for(const auto& path:value.toObject()["Application"].toObject()["DetectedFiles"].toArray())
            if(path.toString().endsWith(".exe",Qt::CaseInsensitive) && pathKey(path.toString())==pathKey(executable))matched=true;
        if(matched)++matches;
        const auto install=pathKey(value.toObject()["Application"].toObject()["InstallDirectory"].toString());
        const auto prefix=install.endsWith('/')?install:install+'/';
        if(install.count('/')>=2 && pathKey(executable).startsWith(prefix)) {
            if(prefix.size()>longest){longest=prefix.size();installMatches=1;}
            else if(prefix.size()==longest)++installMatches;
        }
    }
    if((matches ? matches!=1 : installMatches!=1) || !QFileInfo::exists(bridgePath()))return result;
    QProcess bridge;
#ifdef Q_OS_WIN
    bridge.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args){args->flags|=CREATE_NO_WINDOW;});
#endif
    bridge.setProgram(bridgePath());
    bridge.setArguments({"--local-app-data",localAppData,"--executable",executable});
    bridge.setWorkingDirectory(QFileInfo(bridgePath()).absolutePath());
    bridge.start();
    if(!bridge.waitForStarted(1500))return result;
    QByteArray output;QElapsedTimer elapsed;elapsed.start();
    while(bridge.state()!=QProcess::NotRunning && elapsed.elapsed()<10000 && output.size()<=MaximumOutput) {
        bridge.waitForReadyRead(100);output+=bridge.readAllStandardOutput();
        bridge.readAllStandardError();
    }
    if(bridge.state()!=QProcess::NotRunning){bridge.kill();bridge.waitForFinished(1000);return result;}
    output+=bridge.readAllStandardOutput();
    if(output.size()>MaximumOutput || bridge.exitStatus()!=QProcess::NormalExit || bridge.exitCode()!=0)return result;
    auto parsed=parse(QJsonDocument::fromJson(output).object(),root);
    parsed.watchPaths+=result.watchPaths;parsed.watchPaths.removeDuplicates();return parsed;
}
