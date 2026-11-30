#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <cstdlib>
#include <fstream>

// 测试专用子进程：模拟 PresentMon 的参数和 stdout/stderr，不采集真实游戏。
int main(int argc, char* argv[])
{
    std::string scenario;
    bool stdoutFlag = false, frameTypeFlag = false, displayTimeFlag = false, quietFlag = false;
    std::string residentPid;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--process_name" && i + 1 < argc) scenario = argv[++i];
        else if (arg == "--process_id" && i + 1 < argc) { residentPid = argv[++i]; scenario = "resident"; }
        else if (arg == "--output_stdout") stdoutFlag = true;
        else if (arg == "--track_frame_type") frameTypeFlag = true;
        else if (arg == "--write_display_time") displayTimeFlag = true;
        else if (arg == "--no_console_stats") quietFlag = true;
    }
    if (!stdoutFlag || !frameTypeFlag || !displayTimeFlag || !quietFlag) return 9;
    if (std::getenv("FRAME_LAB_TEST_CAPTURE_DENIED")) {
        std::cerr << "error: PresentMon requires elevated privilege\n" << std::flush;
        return 5;
    }
    if (scenario == "resident" && std::getenv("FRAME_LAB_TEST_REFLEX_MARKERS")) {
        std::cout << "#FrameLabReflex,42,100,0\n#FrameLabReflex,41,101,10\n#FrameLabReflex,42,100,16\n"
            "MsBetweenPresents,ProcessID,SwapChainAddress,TimeInMs,DisplayTimeAbs,FrameType,MsPCLatency,MsUntilDisplayed\n"
            "15,42,0x1,25,30,Application,27.5,5\n#FrameLabReflex,42,101,45\n15,42,0x1,40,45,Application,NA,5\n"
            "15,42,0x1,55,60,Application,nan,-5\n#FrameLabReflex,42,102,90\n15,42,0x1,70,75,Application,32.5,5\n";
        return 0;
    }
    if (scenario == "resident") {
        // PID 定向采集必须提供身份列；不能用无PID的假帧绕过解析器过滤。
        std::cout << "MsBetweenPresents,ProcessID,SwapChainAddress\n";
        for (int i=0;i<3000;++i) {
            const char* switchPath = std::getenv("FRAME_LAB_TEST_CAPTURE_SWITCH");
            const int phase = switchPath ? std::ifstream(switchPath).get() : '1';
            if (phase == '0') {
                // 停住已选画面时，其他 PID 仍有数据，不能让录制误启动。
                std::cout << "3,1,0x2\n";
            } else if (phase == '2') {
                std::cout << "8.3," << residentPid << ",0x2\n";
            } else if (phase == '1') {
                std::cout << "16.7," << residentPid << ",0x1\n";
                if (switchPath && i % 10 == 0) std::cout << "3," << residentPid << ",0x2\n";
            }
            std::cout << std::flush;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return 0;
    }
    if(scenario=="burst"){
        std::cout << "MsBetweenPresents,ProcessID,SwapChainAddress\n";
        // 第一条来自辅助链，主流持续占优，不能按第一帧抢占锁定。
        std::cout << "1,12,0x2\n";
        for(int i=0;i<10000;++i) {
            std::cout << "16,12,0x1\n1,13,0x1\n";
            if (i % 10 == 0) std::cout << "1,12,0x2\n";
        }
        std::cout << "17,12,0x1" << std::flush;return 0;
    }
    if (scenario == "ambiguous") {
        std::cout << "MsBetweenPresents,ProcessID,SwapChainAddress\n";
        for(int i=0;i<20;++i) std::cout << "16,12,0x1\n16,12,0x2\n";
        std::cout << std::flush; return 0;
    }
    if (scenario == "long120") {
        // 快速输入120秒有效时长，只验证自动流程，不是假装真实ETW或壁钟长测。
        std::cout << "Application,MsBetweenPresents\n";
        for(int i=0;i<1200;++i) std::cout << "fixture,100\n";
        std::cout << std::flush;
        // 界面测试显式握手，防止 Debug 渲染慢时子进程先退出、断言失去前提。
        // 仅测试夹具使用；没有握手参数时保留原行为，最多等30秒防止遗留。
        if (const char* releasePath = std::getenv("FRAME_LAB_TEST_CAPTURE_RELEASE")) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            while (!std::ifstream(releasePath).good() && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
        } else std::this_thread::sleep_for(std::chrono::seconds(5));
        return 0;
    }
    if (scenario == "empty") return 0;
    if (scenario == "bad-header") {
        std::cout << "Application,WrongColumn\napp,10\n" << std::flush;
        return 0;
    }
    if (scenario == "long-line") {
        std::cout << std::string(1024 * 1024 + 1, 'x') << std::flush;
        return 0;
    }
    // 标题和 UTF-8 字符均故意拆成不同写入，验证缓冲拼接。
    std::cout << "\xEF\xBB\xBF" "Application,MsBetween" << std::flush;
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    std::cout << "Presents\r\n\r\n\"\xE6" << std::flush;
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    std::cout << "\xB8\xB8" ",game.exe\",16.7\r\napp,NA\napp,0\napp,-1\napp,nan\napp,20\n" << std::flush;
    if (scenario == "resident") {
        // 只为生命周期回归供给持续假帧，不启动ETW、不用于真实验收。
        for (int i=0;i<3000;++i) {
            std::cout << "fixture,16.7\n" << std::flush;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return 0;
    }
    if (scenario == "hold") {
        std::this_thread::sleep_for(std::chrono::seconds(30));
        return 0;
    }
    if (scenario == "error") {
        std::cerr << "simulated failure" << std::flush;
        return 7;
    }
    // Windows QProcess 将异常状态码识别为 CrashExit；无需触发系统崩溃弹窗。
    if (scenario == "crash") return static_cast<int>(0xC0000005u);
    // 合法 stderr 不应污染 CSV；最后一帧没有换行符。
    std::cerr << "diagnostic only\n" << std::flush;
    std::cout << "app,25" << std::flush;
    return 0;
}
