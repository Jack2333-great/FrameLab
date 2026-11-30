#include "core/GameConfigurationDetector.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <iostream>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); int failures = 0;
    // 显式只读探针只输出解析后的白名单字段，不输出原文件中的账户/音频等内容。
    if (argc == 5 && QString::fromLocal8Bit(argv[1]) == "--inspect") {
        const auto result = GameConfigurationDetector::detect(QString::fromLocal8Bit(argv[2]),
            QString::fromLocal8Bit(argv[3]), QString::fromLocal8Bit(argv[4]));
        QJsonObject fields, details; for (auto it = result.fields.cbegin(); it != result.fields.cend(); ++it) fields[it.key()] = it.value();
        for(auto it=result.details.cbegin();it!=result.details.cend();++it)details[it.key()]=it.value();
        std::cout << QJsonDocument(QJsonObject{{"fields", fields}, {"sources", QJsonArray::fromStringList(result.files)},
            {"details",details},{"notes", QJsonArray::fromStringList(result.notes)}}).toJson().toStdString(); return 0;
    }
    auto check = [&](bool ok, const char* name) { std::cout << (ok?"PASS ":"FAIL ") << name << '\n'; if (!ok) ++failures; };
    const QByteArray ini = "[/Script/Engine.GameUserSettings]\nResolutionSizeX=2560\nResolutionSizeY=1440\n"
        "bRayTracingEnabled=True\nUpscalingMethod=DLSS\nUpscalingQualityMode=Quality\n"
        "[ScalabilityGroups]\nsg.ViewDistanceQuality=3\nsg.ShadowQuality=3\nsg.PostProcessQuality=3\nsg.TextureQuality=3\n";
    auto result = GameConfigurationDetector::parseUnreal(ini);
    check(result.fields.value("resolution") == "2560x1440" && result.fields.value("preset") == "UE Epic"
        && result.fields.value("rayTracing") == "true" && result.fields.value("upscaling") == "DLSS", "explicit UE settings");
    auto mixed = ini; mixed.replace("sg.ShadowQuality=3", "sg.ShadowQuality=1");
    check(GameConfigurationDetector::parseUnreal(mixed).fields.value("preset") == "UE Custom", "mixed quality is custom");
    result=GameConfigurationDetector::parseUnreal(ini+"sg.EffectsQuality=8\n");
    check(!result.fields.contains("preset") && result.fields.value("resolution")=="2560x1440",
        "unknown quality cannot become custom or suppress unrelated confirmed fields");
    check(!GameConfigurationDetector::parseUnreal(mixed+"sg.EffectsQuality=8\n").fields.contains("preset"),
        "unknown quality also prevents an otherwise mixed preset inference");
    check(!GameConfigurationDetector::parseUnreal(ini+"sg.TextureQuality=1\n").fields.contains("preset"),
        "conflicting quality cannot be used to infer a preset");
    auto sparse=ini;sparse.replace("sg.TextureQuality=3\n","");
    check(!GameConfigurationDetector::parseUnreal(sparse).fields.contains("preset"),
        "too few known quality values remain unconfirmed");
    result = GameConfigurationDetector::parseUnreal("[/Script/Engine.GameUserSettings]\nResolutionSizeX=-1\nResolutionSizeY=1080\nUpscalingType=2\n[ScalabilityGroups]\nsg.RayTracingQuality=-1\n");
    check(result.fields.isEmpty(), "invalid dimensions and custom enums never guessed");
    result = GameConfigurationDetector::parseUnreal(ini + "[/Script/Other.GameUserSettings]\nResolutionSizeX=1920\n");
    check(!result.fields.contains("resolution"), "conflicting repeated fields rejected");
    check(GameConfigurationDetector::parseUnreal(QByteArray(1024*1024+1, 'x')).fields.isEmpty(), "bounded file input");
    result = GameConfigurationDetector::parseApex("\"VideoConfig\" { \"setting.defaultres\" \"1920\" \"setting.defaultresheight\" \"1080\" }");
    check(result.fields.value("resolution") == "1920x1080" && !result.fields.contains("preset"), "Apex explicit resolution only");
    result = GameConfigurationDetector::parseSlayTheSpire2("{\"fullscreen\":false,\"window_size\":{\"X\":1920,\"Y\":1080}}");
    check(result.fields.value("resolution") == "1920x1080", "Slay saved window resolution");
    result = GameConfigurationDetector::parseSlayTheSpire2("{\"fullscreen\":true,\"window_size\":{\"X\":1920,\"Y\":1080}}");
    check(!result.fields.contains("resolution"), "Slay fullscreen never uses stale window size");
    result = GameConfigurationDetector::parseSlayTheSpire2(R"({"fullscreen":true,"window_size":{"X":1920,"Y":1080},"aspect_ratio":"sixteen_by_nine","vsync":"adaptive","fps_limit":500,"msaa":8,"resize_windows":true,"limit_fps_in_background":true,"private_token":"not-for-report"})");
    check(result.details.value("全屏模式")=="开启" && result.details.value("画面宽高比")=="16:9"
        && result.details.value("垂直同步")=="自适应" && result.details.value("MSAA")=="8×"
        && result.details.value("帧数上限（FPS）").contains("500 FPS")
        && result.details.value("后台限制帧数")=="开启" && !result.fields.contains("resolution")
        && !result.details.values().contains("not-for-report"),
        "Slay verified detailed video settings survive fullscreen without guessing resolution or copying private fields");
    result = GameConfigurationDetector::parseSlayTheSpire2(R"({"fullscreen":"true","vsync":"future-mode","msaa":64,"aspect_ratio":"future-ratio","fps_limit":-1})");
    check(result.fields.isEmpty() && result.details.isEmpty(),
        "Slay unknown enums, mistyped booleans and invalid frame caps remain unconfirmed");
    check(GameConfigurationDetector::parseSlayTheSpire2("not JSON").fields.isEmpty(), "broken Slay settings rejected");
    const QByteArray cs2 = R"("video.cfg" {
        "setting.defaultres" "2560" "setting.defaultresheight" "1440"
        "setting.fullscreen" "1" "setting.nowindowborder" "1"
        "setting.mat_vsync" "0" "setting.msaa_samples" "4"
        "setting.videocfg_shadow_quality" "2" "setting.videocfg_fsr_detail" "0"
        "private_account_token" "do-not-copy"
    })";
    result=GameConfigurationDetector::parseCs2(cs2);
    check(result.fields.value("resolution")=="2560x1440" && result.details.value("MSAA")=="4×"
        && result.details.value("垂直同步")=="关闭" && !result.fields.contains("preset")
        && !result.fields.contains("upscaling") && !result.details.values().contains("do-not-copy"),
        "CS2 reads explicit saved options without guessing preset or leaking unrelated keys");
    auto borderless=cs2; borderless.replace("\"setting.fullscreen\" \"1\"","\"setting.fullscreen\" \"0\"");
    result=GameConfigurationDetector::parseCs2(borderless);
    check(!result.fields.contains("resolution") && result.details.value("文件中的尺寸")=="2560x1440",
        "CS2 borderless never treats a stale window size as current output resolution");
    check(GameConfigurationDetector::parseCs2(cs2.left(cs2.size()-1)).details.isEmpty(),
        "truncated CS2 configuration rejected as a whole");
    check(GameConfigurationDetector::parseCs2(cs2+" junk").fields.isEmpty(),
        "trailing unparsed CS2 content rejected");
    auto duplicate=cs2;duplicate.insert(duplicate.size()-1,"\"setting.defaultres\" \"1920\"");
    check(!GameConfigurationDetector::parseCs2(duplicate).fields.contains("resolution"),
        "conflicting CS2 duplicate key cannot supply a resolution");
    check(GameConfigurationDetector::parseCs2(QByteArray(1024*1024+1,'x')).fields.isEmpty(),
        "CS2 input has a fixed byte limit");
    QTemporaryDir temp; QDir root(temp.path());
    root.mkpath("FSD/Saved/Config/Windows"); root.mkpath("FSD/Binaries/Win64");
    const QString path = temp.filePath("FSD/Saved/Config/Windows/GameUserSettings.ini");
    QFile file(path); file.open(QIODevice::WriteOnly); file.write(ini); file.close();
    const QString exe = temp.filePath("FSD/Binaries/Win64/FSD-Win64-Shipping.exe");
    result = GameConfigurationDetector::detect(exe, temp.filePath("local"), temp.path());
    check(result.files.size() == 1 && result.fields.value("game") == "Deep Rock Galactic"
        && result.fields.value("resolution") == "2560x1440", "target-specific discovery");
    root.mkpath("local/FSD/Saved/Config/Windows");
    QFile second(temp.filePath("local/FSD/Saved/Config/Windows/GameUserSettings.ini"));
    second.open(QIODevice::WriteOnly); second.write(ini); second.close();
    result = GameConfigurationDetector::detect(exe, temp.filePath("local"), temp.path());
    check(result.files.isEmpty() && !result.fields.contains("resolution"), "multiple configurations remain unconfirmed");
    check(GameConfigurationDetector::detect("unknown.exe", temp.path(), temp.path()).files.isEmpty(), "unsupported game safe fallback");
    QTemporaryDir aliases;QDir aliasRoot(aliases.path());
    aliasRoot.mkpath("install/MyGame/Binaries/Win64");
    aliasRoot.mkpath("local/My_Game/Saved/Config/WindowsNoEditor");
    const auto aliasExe=aliases.filePath("install/MyGame/Binaries/Win64/Client-Win64-Shipping.exe");
    const auto aliasPath=aliases.filePath("local/My_Game/Saved/Config/WindowsNoEditor/GameUserSettings.ini");
    QFile aliasFile(aliasPath);aliasFile.open(QIODevice::WriteOnly);aliasFile.write(ini);aliasFile.close();
    const auto aliasLocal=aliases.filePath("local");
    result=GameConfigurationDetector::detect(aliasExe,aliasLocal,aliases.path());
    check(result.files==QStringList{aliasPath} && !result.fields.contains("preset") && !result.details.isEmpty(),
        "UE project-folder alias finds normalized LocalAppData config despite a different executable name");
    check(result.watchPaths.contains(aliasLocal),"local folder index is watched for new aliases");
    result=GameConfigurationDetector::detect(aliases.filePath("install/MyGame/Binaries/Win64/MY_GAME-Win64-Shipping.exe"),aliasLocal,aliases.path());
    check(result.files.size()==1 && !result.fields.contains("preset") && !result.details.isEmpty(),
        "case variants of the same physical configuration do not create false ambiguity");
    check(GameConfigurationDetector::detect(aliases.filePath("other/MyGame.exe"),aliasLocal,aliases.path()).files.isEmpty(),
        "nonstandard executable never searches normalized UE aliases");
    aliasRoot.mkpath("local/MyGameExtra/Saved/Config/Windows");
    QFile unrelated(aliases.filePath("local/MyGameExtra/Saved/Config/Windows/GameUserSettings.ini"));
    unrelated.open(QIODevice::WriteOnly);unrelated.write(ini);unrelated.close();
    check(GameConfigurationDetector::detect(aliasExe,aliasLocal,aliases.path()).files==QStringList{aliasPath},
        "similar names do not match by substring");
    aliasRoot.mkpath("local/my-game/Saved/Config/Windows");
    QFile aliasSecond(aliases.filePath("local/my-game/Saved/Config/Windows/GameUserSettings.ini"));
    aliasSecond.open(QIODevice::WriteOnly);aliasSecond.write(mixed);aliasSecond.close();
    result=GameConfigurationDetector::detect(aliasExe,aliasLocal,aliases.path());
    check(result.files.isEmpty() && !result.fields.contains("preset"),
        "multiple normalized aliases remain ambiguous even when their settings disagree");
    QFile::remove(aliasSecond.fileName());
    aliasRoot.mkpath("local/Client/Saved/Config/Windows");
    QFile exact(aliases.filePath("local/Client/Saved/Config/Windows/GameUserSettings.ini"));
    exact.open(QIODevice::WriteOnly);exact.write(ini);exact.close();
    check(GameConfigurationDetector::detect(aliasExe,aliasLocal,aliases.path()).files.isEmpty(),
        "an exact executable folder cannot hide a conflicting project-folder source");
    QFile::remove(exact.fileName());
    for(int i=0;i<513;++i)aliasRoot.mkpath(QString("local/unrelated%1").arg(i));
    result=GameConfigurationDetector::detect(aliasExe,aliasLocal,aliases.path());
    check(result.files.isEmpty() && !result.fields.contains("preset") && result.notes.join(' ').contains("512"),
        "bounded folder index refuses partial source selection on overflow");
    aliasFile.open(QIODevice::ReadOnly);
    check(aliasFile.readAll()==ini,"alias discovery also leaves source configuration unchanged");
    root.mkpath("steam/userdata/101/730/local/cfg"); root.mkpath("steam/userdata/202/730/local/cfg");
    const QString video=temp.filePath("steam/userdata/101/730/local/cfg/cs2_video.txt");
    QFile videoFile(video);videoFile.open(QIODevice::WriteOnly);videoFile.write(cs2);videoFile.close();
    QFile otherVideo(temp.filePath("steam/userdata/202/730/local/cfg/cs2_video.txt"));
    otherVideo.open(QIODevice::WriteOnly);otherVideo.write(borderless);otherVideo.close();
    result=GameConfigurationDetector::detect("cs2.exe",temp.path(),temp.path(),{},temp.filePath("steam"),101);
    check(result.files==QStringList{video} && result.fields.value("resolution")=="2560x1440",
        "active Steam account selects its CS2 config among multiple accounts");
    result=GameConfigurationDetector::detect("cs2.exe",temp.path(),temp.path(),{},temp.filePath("steam"),303);
    check(result.files.isEmpty() && !result.fields.contains("resolution"),
        "missing active account config never falls back to another account");
    result=GameConfigurationDetector::detect("cs2.exe",temp.path(),temp.path(),{},temp.filePath("steam"));
    check(result.files.isEmpty() && !result.fields.contains("resolution"),
        "unconfirmed multiple Steam accounts remain ambiguous");
    videoFile.open(QIODevice::ReadOnly);
    check(videoFile.readAll()==cs2,"configuration discovery never modifies the source file");
    return failures ? 1 : 0;
}
