// 只读 Direct3D 9Ex 查询：不创建窗口/设备/表面，不设置全屏，不接触游戏内存。
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d9.h>
#include <charconv>
#include <iostream>
#include <string_view>
#include "NativeOverlayWindowInspection.h"

static bool parsePid(std::string_view argument, DWORD& pid)
{
    const auto parsed = std::from_chars(argument.data(), argument.data() + argument.size(), pid);
    return parsed.ec == std::errc{} && parsed.ptr == argument.data() + argument.size() && pid != 0;
}

static int testPidParsing()
{
    struct Case { const char* text; bool valid; DWORD expected; };
    const Case cases[] = {{"1", true, 1}, {"4294967295", true, MAXDWORD}, {"0", false, 0},
        {"-1", false, 0}, {"1x", false, 0}, {"4294967296", false, 0}, {"", false, 0},
        {" 1", false, 0}, {"1 ", false, 0}, {"+1", false, 0}};
    unsigned failed = 0;
    for (const auto& test : cases) {
        DWORD pid{};
        const bool valid = parsePid(test.text, pid);
        if (valid != test.valid || (valid && pid != test.expected)) ++failed;
    }
    std::cout << "PID_PARSE_SELF_TEST cases=10 failed=" << failed << '\n';
    return failed ? 1 : 0;
}

static DWORD foregroundPid()
{
    DWORD pid{};
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid;
}

static void printResult(const char* name, HRESULT result)
{
    std::cout << name << " 0x" << std::hex << static_cast<unsigned long>(result) << std::dec << '\n';
}

int main(int argc, char** argv)
{
    // 确定性自测不初始化 Direct3D/COM，不依赖显示器或游戏是否运行。
    if (argc == 2 && std::string_view(argv[1]) == "--self-test") return testPidParsing();
    // 只影响诊断进程自身，避免把 DPI 虚拟化的窗口坐标当成输出物理像素。
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        std::cout << "OWN_DPI_CONTEXT_ERROR " << GetLastError() << '\n';
    // 可锁定前台 PID；不把后台桌面的能力误报成指定游戏的现场能力。
    DWORD expectedPid{};
    if (argc == 4 && std::string_view(argv[1]) == "--inspect-windows") {
        DWORD overlayPid{};
        if (!parsePid(argv[2], expectedPid) || !parsePid(argv[3], overlayPid) || expectedPid == overlayPid)
            return 2;
        return nativeWindowInspection::inspect(expectedPid, overlayPid);
    }
    if (argc == 2) {
        if (!parsePid(argv[1], expectedPid)) return 2;
    } else if (argc != 1) {
        return 2;
    }
    const DWORD beginPid = foregroundPid();
    std::cout << "FOREGROUND_BEGIN " << beginPid << " EXPECTED " << expectedPid << '\n';
    if (expectedPid && beginPid != expectedPid) return 3;
    const HMONITOR monitor = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTONULL);
    if (!monitor) return 4;

    // UIAccess 不是管理员权限。仅查询自己的令牌，不复制/修改其他进程令牌。
    HANDLE token{};
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        DWORD uiAccess{}, size{};
        if (GetTokenInformation(token, TokenUIAccess, &uiAccess, sizeof(uiAccess), &size))
            std::cout << "OWN_TOKEN_UIACCESS " << uiAccess << '\n';
        else std::cout << "OWN_TOKEN_QUERY_ERROR " << GetLastError() << '\n';
        CloseHandle(token);
    } else std::cout << "OWN_TOKEN_OPEN_ERROR " << GetLastError() << '\n';

    const HMODULE library = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) { std::cout << "D3D9_LOAD_ERROR " << GetLastError() << '\n'; return 5; }
    using CreateEx = HRESULT(WINAPI*)(UINT, IDirect3D9Ex**);
    const auto create = reinterpret_cast<CreateEx>(GetProcAddress(library, "Direct3DCreate9Ex"));
    if (!create) { FreeLibrary(library); return 6; }
    IDirect3D9Ex* d3d{};
    const HRESULT created = create(D3D_SDK_VERSION, &d3d);
    printResult("D3D9_CREATE_EX_HR", created);
    if (FAILED(created) || !d3d) { FreeLibrary(library); return 7; }

    UINT adapter = D3DADAPTER_DEFAULT;
    bool matched = false;
    const UINT count = d3d->GetAdapterCount();
    // GetAdapterMonitor 是真实映射；不能默认所有游戏都位于主适配器。
    for (UINT i = 0; i < count && i < 32; ++i) {
        if (d3d->GetAdapterMonitor(i) == monitor) { adapter = i; matched = true; break; }
    }
    std::cout << "D3D9_ADAPTER_MATCH " << matched << " ADAPTER " << adapter << '\n';
    if (!matched) { d3d->Release(); FreeLibrary(library); return 8; }

    D3DCAPS9 caps{};
    const HRESULT capsResult = d3d->GetDeviceCaps(adapter, D3DDEVTYPE_HAL, &caps);
    printResult("D3D9_DEVICE_CAPS_HR", capsResult);
    std::cout << "D3D9_HARDWARE_OVERLAY " << (SUCCEEDED(capsResult) && (caps.Caps & D3DCAPS_OVERLAY) != 0) << '\n';
    D3DDISPLAYMODEEX mode{};
    mode.Size = sizeof(mode);
    D3DDISPLAYROTATION rotation = D3DDISPLAYROTATION_IDENTITY;
    const HRESULT modeResult = d3d->GetAdapterDisplayModeEx(adapter, &mode, &rotation);
    printResult("D3D9_DISPLAY_MODE_HR", modeResult);
    if (SUCCEEDED(modeResult))
        std::cout << "D3D9_MODE " << mode.Width << 'x' << mode.Height << " HZ " << mode.RefreshRate
                  << " FORMAT " << mode.Format << " ROTATION " << rotation << '\n';

    IDirect3D9ExOverlayExtension* extension{};
    const HRESULT queried = d3d->QueryInterface(__uuidof(IDirect3D9ExOverlayExtension), reinterpret_cast<void**>(&extension));
    printResult("D3D9_OVERLAY_EXTENSION_HR", queried);
    if (SUCCEEDED(queried) && extension && SUCCEEDED(modeResult)) {
        struct Format { const char* label; D3DFORMAT value; };
        const Format formats[] = {{"XRGB8", D3DFMT_X8R8G8B8}, {"ARGB8", D3DFMT_A8R8G8B8}, {"YUY2", D3DFMT_YUY2}};
        struct Size { UINT width, height; };
        const Size sizes[] = {{256, 128}, {640, 256}};
        for (const auto& format : formats) for (const auto& size : sizes) {
            D3DOVERLAYCAPS overlay{};
            const HRESULT result = extension->CheckDeviceOverlayType(adapter, D3DDEVTYPE_HAL,
                size.width, size.height, format.value, &mode, rotation, &overlay);
            std::cout << "D3D9_FORMAT " << format.label << " SIZE " << size.width << 'x' << size.height;
            printResult(" HR", result);
            if (SUCCEEDED(result))
                std::cout << "D3D9_OVERLAY_CAPS " << overlay.Caps << " MAX "
                          << overlay.MaxOverlayDisplayWidth << 'x' << overlay.MaxOverlayDisplayHeight
                          << " NOT_VISIBILITY_PROOF\n";
        }
    }
    if (extension) extension->Release();
    d3d->Release();
    FreeLibrary(library);
    const DWORD endPid = foregroundPid();
    std::cout << "FOREGROUND_END " << endPid << " STABLE " << (beginPid == endPid) << '\n';
    if (expectedPid && endPid != expectedPid) return 3;
    // 成功查询不等于支持叠加；能力结果分别在日志中，不能用 exit=0 作为可见验收。
    return SUCCEEDED(capsResult) && SUCCEEDED(modeResult) ? 0 : 9;
}
