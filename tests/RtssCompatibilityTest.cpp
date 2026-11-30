#include "overlay/GameDetectionService.h"
#include "overlay/GlobalHotkeyManager.h"
#include "overlay/RtssSharedMemoryClient.h"
#include "overlay/RtssOutputHealth.h"

#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <cstring>
#include <iostream>

#define NOMINMAX
#include <windows.h>

#pragma pack(push, 8)
struct TestHeader
{
    DWORD signature;
    DWORD version;
    DWORD appEntrySize;
    DWORD appArrayOffset;
    DWORD appArraySize;
    DWORD osdEntrySize;
    DWORD osdArrayOffset;
    DWORD osdArraySize;
    DWORD osdFrame;
    LONG busy;
    DWORD desktopCaptureFlags;
    DWORD desktopCaptureStats[5];
    DWORD lastForegroundApp;
    DWORD lastForegroundProcessId;
};

struct TestApp
{
    DWORD processId;
    char name[MAX_PATH];
    DWORD flags;
    DWORD time0;
    DWORD time1;
    DWORD frames;
    DWORD frameTime;
};
#pragma pack(pop)

int main(int argc, char** argv)
{
    QApplication application(argc, argv);
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        if (!ok) ++failures;
    };

    const QString mapName = QString("FrameLabRtssTest-%1").arg(QCoreApplication::applicationPid());
    RtssOsdProfileState profile;
    profile.available = true; profile.enabled = true; profile.detectionLevel = 1;
    profile.visibilityAvailable = true; profile.visible = false;
    check(rtssOutputBlocker(profile, true).contains("总显示开关关闭"),
          "master visibility blocker is available without frame metrics");
    profile.visible = true;
    check(rtssOutputBlocker(profile, true).isEmpty(), "enabled compatibility channel has no blocker");
    profile.enabled = false;
    check(rtssOutputBlocker(profile, true).contains("OSD 支持关闭"), "per-game OSD blocker is explicit");
    profile.enabled = true; profile.detectionLevel = 0;
    check(rtssOutputBlocker(profile, true).contains("检测关闭"), "disabled detection is not reported as visible output");
    check(rtssOutputBlocker(profile, false).contains("未运行"), "missing runtime takes precedence over stale profile");
    // 发布计数变化不能冒充相同 PID 的游戏端消费；覆盖失联、回绕、停滞与恢复。
    RtssOutputHealth health;
    RtssApplicationInfo healthGame;
    healthGame.processId = 4242; healthGame.graphicsApi = "Direct3D 11";
    healthGame.osdFrameAvailable = true; healthGame.osdFrame = 90;
    using HealthState = RtssOutputHealth::State;
    check(health.observe(4242, {}, 0) == HealthState::Untracked && health.isError(),
          "successful publication without game tracking is not rendering success");
    check(health.observe(4242, {healthGame}, 10) == HealthState::Waiting,
          "first existing game counter is not evidence of continuous updates");
    healthGame.osdFrame++;
    check(health.observe(4242, {healthGame}, 500) == HealthState::Updating,
          "same PID counter advancement establishes renderer consumption");
    check(health.observe(4242, {healthGame}, 3500) == HealthState::Stalled,
          "stale renderer counter is detected despite continued client publishing");
    healthGame.osdFrame++;
    check(health.observe(4242, {healthGame}, 3600) == HealthState::Updating,
          "renderer consumption recovers after stalling");
    check(health.observe(5555, {healthGame}, 3700) == HealthState::Untracked,
          "another PID cannot certify the target game output");
    check(health.observe(4242, {healthGame}, 3800) == HealthState::Waiting,
          "changing target identity discards prior health evidence");
    healthGame.osdFrame = 0xffffffffu;
    health.observe(4242, {healthGame}, 3900); healthGame.osdFrame = 0;
    check(health.observe(4242, {healthGame}, 4000) == HealthState::Updating,
          "DWORD counter wrap still counts as a new renderer update");
    healthGame.osdFrameAvailable = false;
    check(health.observe(4242, {healthGame}, 4100) == HealthState::CounterUnavailable,
          "legacy entry without OSD counter cannot claim visible output");
    healthGame.graphicsApi = "未知图形 API";
    check(health.observe(4242, {healthGame}, 4200) == HealthState::Untracked,
          "loaded helper without graphics evidence is not an attached renderer");
    health.reset(); healthGame.graphicsApi = "OpenGL"; healthGame.osdFrameAvailable = true;
    check(health.observe(4242, {healthGame}, 4300) == HealthState::Waiting,
          "hidden output resets evidence before the next visible publication");
    const DWORD appOffset = sizeof(TestHeader);
    const DWORD appEntrySize = sizeof(TestApp);
    const DWORD osdEntrySize = 512 + 4096;
    const DWORD osdOffset = appOffset + appEntrySize * 3;
    const DWORD totalSize = osdOffset + osdEntrySize * 3;
    const std::wstring nativeName = mapName.toStdWString();
    HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                        0, totalSize, nativeName.c_str());
    auto* bytes = static_cast<unsigned char*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, totalSize));
    std::memset(bytes, 0, totalSize);
    auto* header = reinterpret_cast<TestHeader*>(bytes);
    header->signature = (DWORD('R') << 24) | (DWORD('T') << 16) | (DWORD('S') << 8) | DWORD('S');
    header->version = 0x00020010;
    header->appEntrySize = appEntrySize; header->appArrayOffset = appOffset; header->appArraySize = 3;
    header->osdEntrySize = osdEntrySize; header->osdArrayOffset = osdOffset; header->osdArraySize = 3;
    header->lastForegroundProcessId = 4242;
    auto* appEntry = reinterpret_cast<TestApp*>(bytes + appOffset);
    appEntry->processId = 4242;
    strcpy_s(appEntry->name, "ExampleGame.exe");
    appEntry->flags = 0x8; appEntry->frameTime = 16667;
    appEntry->time0 = 100; appEntry->time1 = 1100; appEntry->frames = 60;

    RtssSharedMemoryClient client(mapName, "FrameLabTest");
    check(client.isRunning(), "synthetic RTSS map is detected");
    const auto applications = client.applications();
    check(applications.size() == 1 && applications.first().processId == 4242
          && applications.first().graphicsApi == "Direct3D 12"
          && applications.first().foreground,
          "RTSS application and graphics API are parsed");
    check(!applications.first().osdFrameAvailable, "short app entries do not expose out-of-stride OSD fields");
    check(applications.first().sampleStartMs == 100 && applications.first().sampleEndMs == 1100
          && applications.first().sampleFrames == 60, "SDK framerate interval is read without changing protocol offsets");
    QString error;
    check(client.publish("FPS  144\nGPU  97 %", &error), "OSD text is published");
    char* slot = reinterpret_cast<char*>(bytes + osdOffset + osdEntrySize);
    check(QString::fromUtf8(slot + 512).contains("FPS  144")
          && QByteArray(slot + 256).startsWith("FrameLabTest"),
          "third-party OSD slot is claimed with owner");
    const DWORD frameAfterPublish = header->osdFrame;
    header->busy=1;
    const auto unowned=bytes+osdOffset+osdEntrySize*2;
    RtssSharedMemoryClient competitor(mapName,"OtherClient");
    bool temporarilyBusy=false;
    check(!competitor.publish("must not claim",&error,&temporarilyBusy)&&temporarilyBusy&&unowned[256]==0,"busy RTSS lock prevents premature slot claim and is distinguishable from failure");
    header->busy=0;
    check(client.clear(&error) && slot[256] == '\0' && header->osdFrame > frameAfterPublish,
          "owned OSD slot is released");
    // 损坏偏移、计数和跨度不能导致跨映射访问。
    const TestHeader valid=*header;
    header->osdArrayOffset=0xfffffff0;
    check(!client.publish("bad",&error,&temporarilyBusy)&&!temporarilyBusy&&!client.clear(&error)&&!client.isRunning(),"out-of-map OSD offset rejected as permanent failure");
    *header=valid;header->appArraySize=0xffffffff;
    check(client.applications().isEmpty()&&!client.isRunning(),"overflowing app count rejected");
    *header=valid;header->osdEntrySize=0xffffffff;
    check(!client.publish("bad",&error),"overflowing entry stride rejected");
    *header=valid;

    // 本机RTSS 7.3.7使用V2.21：新增Ex2文本区必须被选择，且旧版仍写旧区。
    const DWORD modernEntrySize = 512 + 4096 + 262144 + 32768;
    const DWORD modernTotal = osdOffset + modernEntrySize * 3;
    const std::wstring modernName = (mapName + "-modern").toStdWString();
    HANDLE modernMap = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, modernTotal, modernName.c_str());
    auto* modernBytes = static_cast<unsigned char*>(MapViewOfFile(modernMap, FILE_MAP_ALL_ACCESS, 0, 0, modernTotal));
    if (modernBytes) {
        std::memset(modernBytes, 0, modernTotal);
        auto* modernHeader = reinterpret_cast<TestHeader*>(modernBytes); *modernHeader = valid;
        modernHeader->version = 0x00020015; modernHeader->osdEntrySize = modernEntrySize;
        modernHeader->appArraySize=1; modernHeader->appEntrySize=sizeof(TestApp)+13*sizeof(DWORD);
        auto* modernApp=reinterpret_cast<TestApp*>(modernBytes+appOffset);
        *modernApp=*appEntry;
        // 八个统计字段后是x/y/pixel/color/frame；不得把只读游戏计数当可写控制位。
        reinterpret_cast<DWORD*>(modernBytes+appOffset+sizeof(TestApp))[12]=5678;
        RtssSharedMemoryClient modernClient(QString::fromStdWString(modernName), "ModernProbe");
        const auto modernApplications=modernClient.applications();
        check(modernApplications.size()==1 && modernApplications.first().osdFrameAvailable
              && modernApplications.first().osdFrame==5678, "game-side OSD frame is read at SDK offset");
        char* modernSlot = reinterpret_cast<char*>(modernBytes + osdOffset + modernEntrySize);
        const QString longText(12000, 'X');
        check(modernClient.publish(longText,&error) && std::strlen(modernSlot+512+4096+262144)==12000
              && modernSlot[512]==0, "V2.21 publishes to 32KB Ex2 text rather than obsolete Ex");
        check(modernClient.clear(&error) && modernSlot[256]==0, "modern OSD owner is cleared without changing other slots");
        modernHeader->version=0x00020006;
        check(modernClient.publish("Legacy text",&error) && QByteArray(modernSlot)=="Legacy text",
              "legacy RTSS version still uses 256-byte text");
        modernClient.clear();
        // 声明新版本但条目短时不能向Ex2越界，必须使用仍被跨度覆盖的兼容区。
        modernHeader->version=0x00020015; modernHeader->osdEntrySize=osdEntrySize;
        char* shortSlot = reinterpret_cast<char*>(modernBytes+osdOffset+osdEntrySize);
        check(modernClient.publish("Short entry",&error) && QByteArray(shortSlot+512)=="Short entry",
              "new version with short entries never writes outside the declared stride");
        modernClient.clear(); UnmapViewOfFile(modernBytes);
    } else check(false,"modern RTSS fixture mapping created");
    if (modernMap) CloseHandle(modernMap);

    GameWindowInfo gameWindow;
    gameWindow.processId = 4242; gameWindow.processName = "ExampleGame.exe";
    gameWindow.foreground = true; gameWindow.fullscreenLike = true;
    const GameDetectionResult detection = GameDetectionService::detect({}, true,
        {gameWindow}, applications);
    check(detection.processId == 4242 && detection.rtssTracked
          && detection.graphicsApi == "Direct3D 12",
          "automatic game detection prefers RTSS 3D evidence");
    check(GameDetectionService::isExcludedProcess("explorer.exe")
          && !GameDetectionService::isExcludedProcess("ExampleGame.exe"),
          "desktop processes are excluded conservatively");
    RtssApplicationInfo ordinary;
    ordinary.processId = 666; ordinary.executableName = "OrdinaryHost.exe";
    ordinary.graphicsApi = "未知图形 API"; ordinary.foreground = true;
    check(GameDetectionService::detect({}, true, {}, {ordinary}).processId == 0,
          "ordinary RTSS host without graphics evidence does not trigger monitoring");

    // 复现CS2前台、后台工具被RTSS跟踪时选错目标的路径，不触碰真实游戏/全局RTSS。
    RtssApplicationInfo desktop = ordinary;
    desktop.executableName = "pcsuite.exe"; desktop.graphicsApi = "Direct3D 11";
    desktop.foreground = true;
    check(GameDetectionService::detect({}, true, {}, {desktop}).processId == 0,
          "known desktop 3D utility cannot become a game target");
    desktop.executableName = "OtherTool.exe"; desktop.foreground = false;
    GameWindowInfo cs = gameWindow;
    cs.processId = 777; cs.processName = "cs2.exe"; cs.nativeHandle = 777;
    auto staleForeground = desktop; staleForeground.foreground = true;
    check(GameDetectionService::detect({}, true, {cs}, {staleForeground}).processId == cs.processId,
          "native foreground game wins even over stale foreground RTSS metadata");
    // 实机复现：后台塔2有大型窗口，RTSS的旧前台标记使它与未挂钩CS2恰好同分。
    auto tower = cs;
    tower.processId = 888; tower.processName = "SlayTheSpire2.exe";
    tower.nativeHandle = 888; tower.foreground = false;
    auto staleTower = staleForeground;
    staleTower.processId = tower.processId; staleTower.executableName = tower.processName;
    check(GameDetectionService::detect({}, true, {cs, tower}, {staleTower}).processId == cs.processId,
          "native foreground CS2 replaces stale RTSS foreground fullscreen tower (former 170 tie)");
    cs.foreground = false; tower.foreground = true; staleTower.foreground = false;
    check(GameDetectionService::detect({}, true, {tower, cs}, {staleTower}).processId == tower.processId,
          "native foreground tower wins even when RTSS lags the reverse switch");
    cs.foreground = true; tower.foreground = false; staleTower.foreground = true;
    check(GameDetectionService::detect("SlayTheSpire2.exe", false, {cs,tower}, {staleTower}).processId == tower.processId,
          "explicit recording target remains fixed despite another foreground game");
    check(GameDetectionService::detect({}, true, {cs}, {desktop}).processId == cs.processId,
          "foreground fullscreen game without RTSS wins over background 3D tools");
    check(GameDetectionService::detect({}, true, {}, {desktop}).processId == 0,
          "background RTSS entry alone is not proof of a game");
    desktop.foreground = true;
    check(GameDetectionService::detect("cs2.exe", false, {}, {desktop}).processId == 0,
          "manual game target never accepts unrelated foreground RTSS process");
    check(GameDetectionService::detect("CS2.exe", false, {cs}, {desktop}).processId == cs.processId,
          "manual target uses its own window even when another 3D app is foreground");
    RtssApplicationInfo csApp = desktop;
    csApp.executableName = "cs2.exe"; csApp.processId = cs.processId; csApp.foreground = false;
    auto anotherInstance = cs; anotherInstance.processId = 778;
    const auto mismatched = GameDetectionService::detect("cs2.exe", false, {anotherInstance}, {csApp});
    check(mismatched.processId == csApp.processId && !mismatched.window.nativeHandle,
          "RTSS PID never inherits a window from another same-name instance");
    check(GameDetectionService::detect("cs2.exe", false, {}, {csApp}).rtssTracked,
          "explicit target remains detectable without a native window for fullscreen RTSS output");

    quint32 modifiers = 0, virtualKey = 0;
    check(GlobalHotkeyManager::toNativeShortcut("Ctrl+Shift+F10", &modifiers, &virtualKey, &error)
          && modifiers && virtualKey == VK_F10,
          "global shortcut is translated to Windows key data");
    check(!GlobalHotkeyManager::toNativeShortcut("F10", &modifiers, &virtualKey, &error),
          "unsafe modifier-free global shortcut is rejected");

    QTemporaryDir userDirectory;
    QFile untrusted(userDirectory.filePath("RTSS.exe"));
    check(userDirectory.isValid() && untrusted.open(QIODevice::WriteOnly), "create inert RTSS candidate outside protected directories");
    untrusted.close();
    check(!RtssSharedMemoryClient::isTrustedInstallationDirectory(userDirectory.path()),
          "an existing filename in a user directory cannot be trusted as the RTSS install");

    UnmapViewOfFile(bytes);
    CloseHandle(mapping);

    if (argc >= 2 && QString::fromLocal8Bit(argv[1]) == "--live") {
        RtssSharedMemoryClient live;
        check(live.isInstalled(), "local RTSS installation is detected");
        check(live.isRunning(), "local RTSS shared memory is available");
        if (live.isRunning()) {
            check(live.configureGlobalCompatibility(&error),
                  "RTSS global low-level detection and OSD are enabled");
            check(live.publish("Frame Lab RTSS integration probe", &error),
                  "live RTSS OSD slot accepts Frame Lab text");
            check(live.clear(&error), "live RTSS OSD probe is cleared");
            if (argc >= 3) {
                QProcess game;
                game.start(QString::fromLocal8Bit(argv[2]), {"--seconds", "15"});
                check(game.waitForStarted(3000), "OpenGL test game starts for live RTSS detection");
                bool detected = false;
                QElapsedTimer timer; timer.start();
                const QString expected = QFileInfo(QString::fromLocal8Bit(argv[2])).fileName();
                QVector<RtssApplicationInfo> observedApplications;
                while (!detected && timer.elapsed() < 12000) {
                    observedApplications = live.applications();
                    for (const auto& appInfo : observedApplications)
                        if (appInfo.executableName.compare(expected, Qt::CaseInsensitive) == 0
                            && appInfo.graphicsApi == "OpenGL") detected = true;
                    QApplication::processEvents();
                    QThread::msleep(50);
                }
                if (!detected) {
                    std::cout << "INFO RTSS observed applications:";
                    for (const auto& appInfo : observedApplications)
                        std::cout << ' ' << appInfo.executableName.toStdString()
                                  << '[' << appInfo.graphicsApi.toStdString() << ']';
                    std::cout << '\n';
                }
                check(detected, "live RTSS identifies the project test game and OpenGL API");
                game.terminate();
                if (!game.waitForFinished(1500)) game.kill();
            }
        }
    }
    return failures ? 1 : 0;
}
