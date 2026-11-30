// 只读旧式叠加能力查询：不创建表面，不修改协作级别/分辨率，不进入游戏进程。
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <ddraw.h>
#include <iostream>

struct Selection {
    HMONITOR monitor{};
    GUID guid{};
    bool matched{};
    bool primary{};
    unsigned count{};
};

static BOOL WINAPI selectOutput(GUID* guid, LPWSTR, LPWSTR, LPVOID data, HMONITOR monitor)
{
    auto& selected = *static_cast<Selection*>(data);
    if (++selected.count > 32) return FALSE;
    if (monitor != selected.monitor) return TRUE;
    selected.matched = true;
    selected.primary = guid == nullptr;
    if (guid) selected.guid = *guid;
    return FALSE;
}

int main()
{
    Selection selected;
    const HWND foreground = GetForegroundWindow();
    DWORD pid{};
    GetWindowThreadProcessId(foreground, &pid);
    selected.monitor = MonitorFromWindow(foreground, MONITOR_DEFAULTTOPRIMARY);
    // 仅使用系统库，避免搜索路径中同名DLL；不动态下载任何组件。
    const HMODULE library = LoadLibraryExW(L"ddraw.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) { std::cout << "DDRAW_LOAD_ERROR " << GetLastError() << '\n'; return 4; }
    const auto enumerate = reinterpret_cast<decltype(&DirectDrawEnumerateExW)>(GetProcAddress(library, "DirectDrawEnumerateExW"));
    const auto create = reinterpret_cast<decltype(&DirectDrawCreateEx)>(GetProcAddress(library, "DirectDrawCreateEx"));
    if (!enumerate || !create) { FreeLibrary(library); return 5; }
    const HRESULT enumerated = enumerate(selectOutput, &selected, DDENUM_ATTACHEDSECONDARYDEVICES);
    std::cout << "DDRAW_ENUM_HR " << std::hex << enumerated << std::dec
              << " MATCHED " << selected.matched << " OUTPUTS_VISITED " << selected.count
              << " FOREGROUND_PID " << pid << '\n';
    if (enumerated == E_NOTIMPL) {
        // 某些现代驱动不实现旧式枚举。仅在已确认是主显示器时查询默认设备，
        // 不将主设备的能力冒充其他显示器的能力。
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(selected.monitor, &info) && (info.dwFlags & MONITORINFOF_PRIMARY)) {
            selected.matched = true;
            selected.primary = true;
            std::cout << "DDRAW_PRIMARY_FALLBACK MONITOR_VERIFIED\n";
        }
    }
    if (!selected.matched || (FAILED(enumerated) && enumerated != E_NOTIMPL)) { FreeLibrary(library); return 6; }
    IDirectDraw7* draw{};
    const HRESULT created = create(selected.primary ? nullptr : &selected.guid,
                                  reinterpret_cast<void**>(&draw), IID_IDirectDraw7, nullptr);
    std::cout << "DDRAW_CREATE_HR " << std::hex << created << std::dec << '\n';
    if (FAILED(created) || !draw) { FreeLibrary(library); return 7; }
    DDCAPS hardware{}, emulation{};
    hardware.dwSize = sizeof(hardware);
    emulation.dwSize = sizeof(emulation);
    const HRESULT caps = draw->GetCaps(&hardware, &emulation);
    std::cout << "DDRAW_CAPS_HR " << std::hex << caps << std::dec << '\n';
    if (SUCCEEDED(caps)) {
        std::cout << "DDRAW_HARDWARE_OVERLAY " << ((hardware.dwCaps & DDCAPS_OVERLAY) != 0)
                  << " MAX_VISIBLE " << hardware.dwMaxVisibleOverlays
                  << " CURRENT_VISIBLE " << hardware.dwCurrVisibleOverlays
                  << " SURFACE_OVERLAY " << ((hardware.ddsCaps.dwCaps & DDSCAPS_OVERLAY) != 0) << '\n';
        std::cout << "DDRAW_EMULATION_OVERLAY " << ((emulation.dwCaps & DDCAPS_OVERLAY) != 0)
                  << " NOT_VISIBILITY_PROOF\n";
    }
    draw->Release(); // 释放COM后再卸载库；没有表面或模式需要恢复。
    FreeLibrary(library);
    return SUCCEEDED(caps) ? 0 : 8;
}
