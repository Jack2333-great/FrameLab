#pragma once

// 只检查限定 PID 的窗口；不移动窗口、不修改 cloak/层级、不读取窗口文本。
#include <dwmapi.h>
#include <shobjidl.h>

namespace nativeWindowInspection {
struct Survey {
    DWORD gamePid{}, overlayPid{};
    HWND gameWindow{};
    IVirtualDesktopManager* desktops{};
    GUID gameDesktop{};
    HRESULT gameDesktopResult{E_FAIL};
    unsigned visited{}, matched{};
};

inline BOOL CALLBACK inspectWindow(HWND window, LPARAM parameter)
{
    auto& survey = *reinterpret_cast<Survey*>(parameter);
    const unsigned rank = survey.visited++;
    if (survey.visited > 4096 || survey.matched >= 64) return FALSE;
    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    if (pid != survey.gamePid && pid != survey.overlayPid) return TRUE;
    ++survey.matched;
    RECT bounds{};
    const bool haveBounds = GetWindowRect(window, &bounds) != FALSE;
    DWORD ownerPid{};
    if (const HWND owner = GetWindow(window, GW_OWNER)) GetWindowThreadProcessId(owner, &ownerPid);
    DWORD cloaked{};
    const HRESULT cloakResult = DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    BOOL currentDesktop = FALSE;
    GUID desktop{};
    HRESULT currentResult = E_NOINTERFACE, desktopResult = E_NOINTERFACE;
    if (survey.desktops) {
        currentResult = survey.desktops->IsWindowOnCurrentVirtualDesktop(window, &currentDesktop);
        desktopResult = survey.desktops->GetWindowDesktopId(window, &desktop);
    }
    const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    std::cout << "WINDOW_STATE pid=" << pid << " hwnd=" << reinterpret_cast<ULONG_PTR>(window)
        << " rank=" << rank << " foreground=" << (window == survey.gameWindow)
        << " visible=" << bool(IsWindowVisible(window)) << " iconic=" << bool(IsIconic(window))
        << " topmost=" << bool(style & WS_EX_TOPMOST) << " ownerPid=" << ownerPid
        << " cloakHr=0x" << std::hex << static_cast<unsigned long>(cloakResult)
        << " cloak=" << std::dec << cloaked
        << " desktopHr=0x" << std::hex << static_cast<unsigned long>(currentResult)
        << " desktopIdHr=0x" << static_cast<unsigned long>(desktopResult)
        << " currentDesktop=" << std::dec << bool(currentDesktop)
        << " sameGameDesktopKnown=" << (SUCCEEDED(desktopResult) && SUCCEEDED(survey.gameDesktopResult))
        << " sameGameDesktop=" << (SUCCEEDED(desktopResult) && SUCCEEDED(survey.gameDesktopResult)
            && IsEqualGUID(desktop, survey.gameDesktop))
        << " rectKnown=" << haveBounds << " rect=" << bounds.left << ',' << bounds.top << ','
        << bounds.right << ',' << bounds.bottom << '\n';
    return TRUE;
}

inline int inspect(DWORD gamePid, DWORD overlayPid)
{
    Survey survey;
    survey.gamePid = gamePid;
    survey.overlayPid = overlayPid;
    survey.gameWindow = GetForegroundWindow();
    DWORD beginPid{};
    GetWindowThreadProcessId(survey.gameWindow, &beginPid);
    std::cout << "WINDOW_SURVEY_BEGIN foreground=" << beginPid << " expected=" << gamePid << '\n';
    if (beginPid != gamePid) return 3;
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HRESULT created = E_FAIL;
    if (SUCCEEDED(initialized)) {
        created = CoCreateInstance(__uuidof(VirtualDesktopManager), nullptr, CLSCTX_INPROC_SERVER,
            __uuidof(IVirtualDesktopManager), reinterpret_cast<void**>(&survey.desktops));
        if (SUCCEEDED(created) && survey.desktops)
            survey.gameDesktopResult = survey.desktops->GetWindowDesktopId(survey.gameWindow, &survey.gameDesktop);
    }
    std::cout << "WINDOW_DESKTOP_MANAGER_HR 0x" << std::hex << static_cast<unsigned long>(created) << std::dec << '\n';
    const BOOL enumerated = EnumWindows(inspectWindow, reinterpret_cast<LPARAM>(&survey));
    if (survey.desktops) survey.desktops->Release();
    if (SUCCEEDED(initialized)) CoUninitialize();
    DWORD endPid{};
    GetWindowThreadProcessId(GetForegroundWindow(), &endPid);
    std::cout << "WINDOW_SURVEY_END matched=" << survey.matched << " foreground=" << endPid
        << " stable=" << (beginPid == endPid) << " enumFinished=" << bool(enumerated) << '\n';
    if (endPid != gamePid) return 3;
    return enumerated && survey.matched ? 0 : 10;
}
}
