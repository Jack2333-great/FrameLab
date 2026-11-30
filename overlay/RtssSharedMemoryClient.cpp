#include "RtssSharedMemoryClient.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QSettings>
#include <QStringConverter>
#include <algorithm>
#include <numeric>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <winver.h>
#include <intrin.h>
#include <cstring>
#include "tools/PermissionHost/Authorization.h"
#endif

namespace {
#ifdef Q_OS_WIN
bool systemPrincipal(PSID sid)
{
    if (IsWellKnownSid(sid, WinLocalSystemSid) || IsWellKnownSid(sid, WinBuiltinAdministratorsSid)) return true;
    LPWSTR name = nullptr;
    if (!ConvertSidToStringSidW(sid, &name)) return false;
    const bool installer = QString::fromWCharArray(name)
        == QStringLiteral("S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464");
    LocalFree(name);
    return installer;
}

bool protectedObject(const QString& path, DWORD writes)
{
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    PSID owner = nullptr;
    PACL acl = nullptr;
    if (GetNamedSecurityInfoW(native.c_str(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
            &owner, nullptr, &acl, nullptr, &descriptor) != ERROR_SUCCESS) return false;
    bool protectedAcl = owner && acl && systemPrincipal(owner);
    for (DWORD i = 0; protectedAcl && i < acl->AceCount; ++i) {
        void* entry = nullptr;
        if (!GetAce(acl, i, &entry)) { protectedAcl = false; break; }
        const auto* header = static_cast<const ACE_HEADER*>(entry);
        if (header->AceFlags & INHERIT_ONLY_ACE || header->AceType == ACCESS_DENIED_ACE_TYPE) continue;
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE) { protectedAcl = false; break; }
        auto* ace = static_cast<ACCESS_ALLOWED_ACE*>(entry);
        DWORD mask = ace->Mask;
        GENERIC_MAPPING mapping{FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
        MapGenericMask(&mask, &mapping);
        if ((mask & writes) && !systemPrincipal(&ace->SidStart)) protectedAcl = false;
    }
    LocalFree(descriptor);
    return protectedAcl;
}

constexpr DWORD replaceRights = WRITE_DAC | WRITE_OWNER | DELETE | FILE_DELETE_CHILD;
constexpr DWORD writeRights = replaceRights | FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES;

QString trustedDirectory(const QString& path)
{
    using namespace FrameLabAuthorization;
    if (!QDir::isAbsolutePath(path)) return {};
    const auto absolute = QDir::cleanPath(QDir::fromNativeSeparators(path));
    const auto directory = QFileInfo(absolute).canonicalFilePath();
    if (directory.isEmpty() || directory.compare(absolute, Qt::CaseInsensitive) || !noReparse(absolute)) return {};
    for (const auto* id : {&FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramFilesX64}) {
        const auto known = knownFolder(*id);
        if (known.isEmpty()) continue;
        const auto root = QFileInfo(known).canonicalFilePath();
        if (root.isEmpty() || root.compare(known, Qt::CaseInsensitive)
            || !directory.startsWith(root + '/', Qt::CaseInsensitive)) continue;
        bool good = true;
        for (QString candidate = directory;; candidate = QFileInfo(candidate).absolutePath()) {
            const auto inRoot = candidate.compare(root, Qt::CaseInsensitive) == 0
                || candidate.startsWith(root + '/', Qt::CaseInsensitive);
            if (!protectedObject(candidate, inRoot ? writeRights : replaceRights)) { good = false; break; }
            if (QFileInfo(candidate).absolutePath() == candidate) break;
        }
        if (good) return directory;
    }
    return {};
}

bool protectedImage(const QString& file)
{
    return QFileInfo(file).isFile() && FrameLabAuthorization::noReparse(file) && protectedObject(file, writeRights);
}

bool protectedDependencies(const QString& directory)
{
    const auto images = QDir(directory).entryInfoList({"*.dll"}, QDir::Files | QDir::Hidden | QDir::System);
    return std::all_of(images.begin(), images.end(), [](const QFileInfo& info) { return protectedImage(info.filePath()); });
}

// 这里只声明 Frame Lab 实际使用的协议前缀，避免复制或绑定整份第三方 SDK 头文件。
#pragma pack(push, 8)
struct RtssHeader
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

struct RtssAppPrefix
{
    DWORD processId;
    char name[MAX_PATH];
    DWORD flags;
    DWORD time0;
    DWORD time1;
    DWORD frames;
    DWORD frameTime;
};
struct RtssAppOsdPrefix
{
    RtssAppPrefix application;
    DWORD statistics[8];
    DWORD x, y, pixel, color, frame;
};
#pragma pack(pop)

constexpr DWORD rtssSignature =
    (static_cast<DWORD>('R') << 24) | (static_cast<DWORD>('T') << 16)
    | (static_cast<DWORD>('S') << 8) | static_cast<DWORD>('S');
constexpr DWORD minimumVersion = 0x00020000;
constexpr qsizetype osdTextOffset = 0;
constexpr qsizetype osdOwnerOffset = 256;
constexpr qsizetype osdExtendedOffset = 512;
constexpr qsizetype osdLegacyCapacity = 256;
constexpr qsizetype osdOwnerCapacity = 256;
constexpr qsizetype osdExtendedCapacity = 4096;
constexpr qsizetype osdExtended2Offset = osdExtendedOffset + osdExtendedCapacity + 262144;
constexpr qsizetype osdExtended2Capacity = 32768;

class MappingView
{
public:
    explicit MappingView(const QString& name, DWORD access)
    {
        const std::wstring native = name.toStdWString();
        handle = OpenFileMappingW(access, FALSE, native.c_str());
        if (handle) address = MapViewOfFile(handle, access, 0, 0, 0);
        MEMORY_BASIC_INFORMATION region{};
        if (address && VirtualQuery(address, &region, sizeof(region)) == sizeof(region)
            && region.State == MEM_COMMIT && region.BaseAddress == address) length = region.RegionSize;
    }
    ~MappingView()
    {
        if (address) UnmapViewOfFile(address);
        if (handle) CloseHandle(handle);
    }
    bool valid() const { return handle && address && length >= sizeof(RtssHeader); }
    bool contains(DWORD offset, DWORD stride, DWORD count) const
    {
        // 用除法验证范围，不能先做可能溢出的 offset + count * stride。
        return offset >= sizeof(RtssHeader) && stride > 0 && count <= 4096
            && offset <= length && count <= (length - offset) / stride;
    }
    bool snapshot(RtssHeader& out) const
    {
        if (!valid()) return false;
        std::memcpy(&out, address, sizeof(out));
        return out.signature == rtssSignature && out.version >= minimumVersion
            && out.osdEntrySize >= 512 && out.osdArraySize > 1
            && contains(out.osdArrayOffset, out.osdEntrySize, out.osdArraySize)
            && (out.appArraySize == 0 || (out.appEntrySize >= sizeof(RtssAppPrefix)
                && contains(out.appArrayOffset, out.appEntrySize, out.appArraySize)));
    }
    RtssHeader* header() const { return static_cast<RtssHeader*>(address); }
    unsigned char* bytes() const { return static_cast<unsigned char*>(address); }

private:
    HANDLE handle = nullptr;
    void* address = nullptr;
    SIZE_T length = 0;
};

QString apiName(DWORD flags)
{
    switch (flags & 0x0000ffff) {
    case 0x1: return QStringLiteral("OpenGL");
    case 0x2: return QStringLiteral("DirectDraw");
    case 0x3: return QStringLiteral("Direct3D 8");
    case 0x4: return QStringLiteral("Direct3D 9");
    case 0x5: return QStringLiteral("Direct3D 9Ex");
    case 0x6: return QStringLiteral("Direct3D 10");
    case 0x7: return QStringLiteral("Direct3D 11");
    case 0x8: return QStringLiteral("Direct3D 12");
    case 0x9: return QStringLiteral("Direct3D 12 AFR");
    case 0xA: return QStringLiteral("Vulkan");
    default: return QStringLiteral("未知图形 API");
    }
}

bool acquireWriteLock(RtssHeader* header)
{
    if (header->version < 0x0002000e) return true;
    return _interlockedbittestandset(&header->busy, 0) == 0;
}

void releaseWriteLock(RtssHeader* header)
{
    if (header->version >= 0x0002000e) header->busy = 0;
}

/*
 * RTSS SDK 通过 RTSSHooks(64).dll 暴露配置接口。
 * OSD 和限帧分别操作 RTSS 的指定属性，不写入自定义 Hook 或反作弊相关参数。
 */
bool applicationProfileName(const QString& name)
{
    return name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)
        && !name.contains('/') && !name.contains('\\')
        && FrameLabAuthorization::safeRelative(name);
}

// RTSS 在 Profiles 下保存应用配置，新版使用 .exe.cfg，旧版也可使用 .exe。
QString applicationProfilePath(const QDir& profiles, const QString& name)
{
    for (const auto& candidate : {name + ".cfg", name}) {
        const QString path = profiles.filePath(candidate);
        if (QFileInfo(path).isFile()) return path;
    }
    return {};
}

// 保留其余配置的原始字节和换行。移除这些键后 RTSS 会回退到全局帧率。
QByteArray withoutFrameLimit(const QByteArray& data)
{
    const bool utf16le = data.startsWith("\xff\xfe");
    const bool utf16be = data.startsWith("\xfe\xff");
    const qsizetype bomBytes = (utf16le || utf16be) ? 2 : data.startsWith("\xef\xbb\xbf") ? 3 : 0;
    const auto encoding = utf16be ? QStringConverter::Utf16BE : QStringConverter::Utf16LE;
    QStringDecoder decoder(encoding);
    const QByteArrayView body = QByteArrayView(data).sliced(bomBytes);
    const QString source = (utf16le || utf16be) ? QString(decoder(body)) : QString::fromLatin1(body);
    if (decoder.hasError()) return data;

    QStringList kept;
    bool inFramerate = false;
    bool removed = false;
    for (const auto& line : source.split('\n')) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith('['))
            inFramerate = trimmed.section(']', 0, 0).trimmed().compare("[Framerate", Qt::CaseInsensitive) == 0;
        const auto equal = trimmed.indexOf('=');
        if (inFramerate && equal >= 0) {
            const QString key = trimmed.left(equal).trimmed().toLower();
            if (key == "limit" || key == "limitdenominator" || key == "limittime" || key == "limittimedenominator") {
                removed = true;
                continue;
            }
        }
        kept.append(line);
    }
    if (!removed) return data;
    const QString rewritten = kept.join('\n');
    QStringEncoder encoder(encoding);
    return data.left(bomBytes)
        + ((utf16le || utf16be) ? QByteArray(encoder(rewritten)) : rewritten.toLatin1());
}

class RtssProfileApi
{
public:
    explicit RtssProfileApi(const QString& installationDirectory)
        : profiles(QDir(installationDirectory).filePath("Profiles"))
    {
        const auto file = QDir(installationDirectory).filePath(sizeof(void*) == 8 ? "RTSSHooks64.dll" : "RTSSHooks.dll");
        if (!protectedImage(file) || !protectedDependencies(installationDirectory)) return;
        const auto native = QDir::toNativeSeparators(file).toStdWString();
        library = LoadLibraryExW(native.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library) return;
        loadProfile = reinterpret_cast<LoadProfile>(GetProcAddress(library, "LoadProfile"));
        saveProfile = reinterpret_cast<SaveProfile>(GetProcAddress(library, "SaveProfile"));
        getProperty = reinterpret_cast<GetProperty>(GetProcAddress(library, "GetProfileProperty"));
        setProperty = reinterpret_cast<SetProperty>(GetProcAddress(library, "SetProfileProperty"));
        updateProfiles = reinterpret_cast<UpdateProfiles>(GetProcAddress(library, "UpdateProfiles"));
        getFlags = reinterpret_cast<GetFlags>(GetProcAddress(library, "GetFlags"));
        setFlags = reinterpret_cast<SetFlags>(GetProcAddress(library, "SetFlags"));
    }

    ~RtssProfileApi() { if (library) FreeLibrary(library); }
    RtssProfileApi(const RtssProfileApi&) = delete;
    RtssProfileApi& operator=(const RtssProfileApi&) = delete;

    bool valid() const
    {
        return library && loadProfile && saveProfile && getProperty
            && setProperty && updateProfiles;
    }

    bool ensureGlobalCompatibility(QString* error) const
    {
        if (!valid()) {
            if (error) *error = QStringLiteral("无法加载 RTSS 官方配置接口。");
            return false;
        }
        loadProfile("");
        DWORD detectionLevel = 0;
        DWORD enableOsd = 0;
        if (!getProperty("AppDetectionLevel", reinterpret_cast<LPBYTE>(&detectionLevel),
                         sizeof(detectionLevel))
            || !getProperty("EnableOSD", reinterpret_cast<LPBYTE>(&enableOsd), sizeof(enableOsd))) {
            if (error) *error = QStringLiteral("无法读取 RTSS 全局兼容性配置。");
            return false;
        }

        bool changed = false;
        if (detectionLevel == 0) {
            // Low 足以覆盖常见 D3D/OpenGL/Vulkan 游戏，且比 Medium/High 更保守。
            detectionLevel = 1;
            if (!setProperty("AppDetectionLevel", reinterpret_cast<LPBYTE>(&detectionLevel),
                             sizeof(detectionLevel))) {
                if (error) *error = QStringLiteral("无法启用 RTSS 低级应用检测。");
                return false;
            }
            changed = true;
        }
        if (enableOsd == 0) {
            enableOsd = 1;
            if (!setProperty("EnableOSD", reinterpret_cast<LPBYTE>(&enableOsd), sizeof(enableOsd))) {
                if (error) *error = QStringLiteral("无法启用 RTSS OSD。");
                return false;
            }
            changed = true;
        }
        if (changed) saveProfile("");
        updateProfiles();
        return true;
    }

    RtssOsdProfileState readOsdProfile(const QString& processName, QString* error) const
    {
        RtssOsdProfileState state;
        if (!valid()) {
            if (error) *error = QStringLiteral("无法加载 RTSS 官方配置接口。");
            return state;
        }
        const QByteArray name = QFileInfo(processName).fileName().toLocal8Bit();
        loadProfile(name.constData());
        DWORD enabled = 0, x = 0, y = 0, detection = 0, zoom = 0;
        auto read = [this](const char* key, DWORD& value) {
            return getProperty(key, reinterpret_cast<LPBYTE>(&value), sizeof(value)) != FALSE;
        };
        state.available = read("EnableOSD", enabled) && read("AppDetectionLevel", detection)
            && read("PositionX", x) && read("PositionY", y) && read("ZoomRatio", zoom);
        state.detectionLevel = detection; state.zoom = zoom;
        state.enabled = enabled != 0;
        state.positionX = static_cast<qint32>(x); state.positionY = static_cast<qint32>(y);
        state.visibilityAvailable = getFlags != nullptr;
        state.visible = getFlags && (getFlags() & 1u);
        if (!state.available && error) *error = QStringLiteral("无法读取 RTSS 目标游戏显示配置。");
        return state;
    }

    RtssFrameLimit readFrameLimit(const QString& processName, QString* error) const
    {
        const QByteArray name = processName.toLocal8Bit();
        if (!validFrameLimitTarget(processName, name, error)) return {};
        loadProfile(name.constData());
        RtssFrameLimit result = loadedFrameLimit();
        result.applicationProfile = !processName.isEmpty() && !applicationProfilePath(profiles, processName).isEmpty();
        if (!result.available && error) *error = QStringLiteral("无法读取 RTSS 帧率上限。");
        return result;
    }

    bool saveFrameLimit(const QString& processName, quint32 numerator, quint32 denominator,
                        QString* error, std::optional<RtssFrameLimitMode> mode) const
    {
        const QByteArray name = processName.toLocal8Bit();
        if (!validFrameLimitTarget(processName, name, error)) return false;
        if (!safeProfileFiles(processName)) {
            if (error) *error = QStringLiteral("RTSS 配置目录或文件未通过权限检查。");
            return false;
        }
        if (!denominator) {
            if (error) *error = QStringLiteral("帧率上限无效。");
            return false;
        }
        const quint32 divisor = std::gcd(numerator, denominator);
        DWORD fpsNumerator = numerator / divisor;
        DWORD fpsDenominator = denominator / divisor;

        loadProfile(name.constData());
        const RtssFrameLimit previous = loadedFrameLimit();
        if (!previous.available) {
            if (error) *error = QStringLiteral("无法读取原有的 RTSS 帧率上限。");
            return false;
        }
        if (mode && !previous.syncMode.has_value()) {
            if (error) *error = QStringLiteral("当前 RTSS 版本不支持设置限帧模式。");
            return false;
        }
        if (fpsDenominator != 1 && !supportsFractionalLimit()) {
            if (error) *error = QStringLiteral("当前 RTSS 版本只支持整数帧率上限。");
            return false;
        }
        const auto write = [this](const char* key, DWORD value) {
            return setProperty(key, reinterpret_cast<LPBYTE>(&value), sizeof(value));
        };
        // SDK 会按当前分母校验上限。先把临时副本归零，再切换单位，最后保存一次。
        if ((previous.denominator != fpsDenominator && (!write("FramerateLimit", 0)
                || !write("FramerateLimitDenominator", fpsDenominator)))
            || !write("FramerateLimit", fpsNumerator)) {
            if (error) *error = QStringLiteral("RTSS 不支持此帧率上限，请检查输入数值。");
            return false;
        }

        // 使用同一个正在编辑的游戏配置，一次保存上限和模式。
        if (mode && !write("SyncLimiter", static_cast<DWORD>(*mode))) {
            if (error) *error = QStringLiteral("RTSS 未接受此限帧模式。");
            return false;
        }
        saveProfile(name.constData());
        loadProfile(name.constData());
        const RtssFrameLimit stored = loadedFrameLimit();
        if (!stored.available || quint64(stored.numerator) * fpsDenominator != quint64(fpsNumerator) * stored.denominator
            || (mode && stored.syncMode != static_cast<quint32>(*mode))
            || (!processName.isEmpty() && applicationProfilePath(profiles, processName).isEmpty())) {
            if (error) *error = QStringLiteral("无法确认 RTSS 已保存设置。请检查配置目录的写入权限。");
            return false;
        }
        notifyFrameLimitUpdated();
        return true;
    }

    bool removeFrameLimit(const QString& processName, QString* error) const
    {
        if (!applicationProfileName(processName)) {
            if (error) *error = QStringLiteral("请选择有效的游戏程序。");
            return false;
        }
        if (!validFrameLimitTarget(processName, processName.toLocal8Bit(), error)) return false;
        if (!safeProfileFiles(processName)) {
            if (error) *error = QStringLiteral("RTSS 配置目录或文件未通过权限检查。");
            return false;
        }
        const QString path = applicationProfilePath(profiles, processName);
        if (path.isEmpty()) return true;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            if (error) *error = QStringLiteral("无法读取游戏的 RTSS 配置。");
            return false;
        }
        const QByteArray before = file.readAll();
        if (file.error() != QFileDevice::NoError) {
            if (error) *error = QStringLiteral("无法完整读取游戏的 RTSS 配置。");
            return false;
        }
        file.close();
        const QByteArray after = withoutFrameLimit(before);
        if (before == after) return true;

        QSaveFile replacement(path);
        if (!replacement.open(QIODevice::WriteOnly) || replacement.write(after) != after.size()) {
            if (error) *error = QStringLiteral("无法保存游戏的 RTSS 配置。");
            return false;
        }
        if (!file.open(QIODevice::ReadOnly) || file.readAll() != before || file.error() != QFileDevice::NoError) {
            if (error) *error = QStringLiteral("RTSS 配置刚被修改，请重试。");
            return false;
        }
        file.close();
        if (!replacement.commit()) {
            if (error) *error = QStringLiteral("无法保存游戏的 RTSS 配置。");
            return false;
        }
        notifyFrameLimitUpdated();
        return true;
    }

    bool enableVisibility(QString* error) const
    {
        if (!getFlags || !setFlags) {
            if (error) *error = QStringLiteral("无法加载 RTSS 显示开关接口。");
            return false;
        }
        // 与官方HotkeyHandler的OSD On一致，不触碰限帧或Hook安全选项。
        setFlags(~DWORD(1), DWORD(1));
        // 官方通知让RTSS自己的设置界面同步总开关，不模拟鼠标/键盘。
        if (const HWND rtss = FindWindowW(nullptr, L"RTSS")) PostMessageW(rtss, WM_APP + 100, 0, 0);
        if ((getFlags() & 1u) != 0) return true;
        if (error) *error = QStringLiteral("RTSS 未接受显示开关，请检查权限或在 RTSS 中手动打开 Show On-Screen Display。");
        return false;
    }

private:
    void notifyFrameLimitUpdated() const
    {
        updateProfiles();
        if (const HWND window = FindWindowW(nullptr, L"RTSS")) PostMessageW(window, WM_APP + 100, 0, 0);
    }

    bool validFrameLimitTarget(const QString& processName, const QByteArray& name, QString* error) const
    {
        if (!valid()) {
            if (error) *error = QStringLiteral("无法加载 RTSS 官方配置接口。");
            return false;
        }
        if (!processName.isEmpty() && (!applicationProfileName(processName) || QString::fromLocal8Bit(name) != processName)) {
            if (error) *error = QStringLiteral("RTSS 无法识别此游戏程序名称。");
            return false;
        }
        return true;
    }

    bool safeProfileFiles(const QString& processName) const
    {
        if (trustedDirectory(profiles.absolutePath()).isEmpty()) return false;
        const QString base = processName.isEmpty() ? QStringLiteral("Global") : processName;
        for (const QString& name : {base, base + ".cfg"}) {
            const QString path = profiles.filePath(name);
            const auto native = QDir::toNativeSeparators(path).toStdWString();
            const DWORD attributes = GetFileAttributesW(native.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES) {
                if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;
                continue;
            }
            if ((attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))
                || !protectedObject(path, writeRights)) return false;
            // 避免通过配置文件硬链接修改同卷的其他文件。
            const HANDLE file = CreateFileW(native.c_str(), FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (file == INVALID_HANDLE_VALUE) return false;
            BY_HANDLE_FILE_INFORMATION info{};
            const bool singleLink = GetFileInformationByHandle(file, &info) && info.nNumberOfLinks == 1;
            CloseHandle(file);
            if (!singleLink) return false;
        }
        return true;
    }

    bool supportsFractionalLimit() const
    {
        DWORD value = 1;
        return getProperty("FramerateLimitDenominator", reinterpret_cast<LPBYTE>(&value), sizeof(value));
    }

    RtssFrameLimit loadedFrameLimit() const
    {
        DWORD numerator = 0;
        DWORD denominator = 1;
        RtssFrameLimit result;
        result.available = getProperty("FramerateLimit", reinterpret_cast<LPBYTE>(&numerator), sizeof(numerator));
        if (!getProperty("FramerateLimitDenominator", reinterpret_cast<LPBYTE>(&denominator), sizeof(denominator)))
            denominator = 1; // 较旧 RTSS 只暴露整数上限。
        result.numerator = numerator;
        result.denominator = qMax<DWORD>(1, denominator);
        DWORD syncMode = 0;
        if (getProperty("SyncLimiter", reinterpret_cast<LPBYTE>(&syncMode), sizeof(syncMode)))
            result.syncMode = syncMode;
        return result;
    }

    using LoadProfile = void (*)(const char*);
    using SaveProfile = void (*)(const char*);
    using GetProperty = BOOL (*)(const char*, LPBYTE, DWORD);
    using SetProperty = BOOL (*)(const char*, LPBYTE, DWORD);
    using UpdateProfiles = void (*)();
    using GetFlags = DWORD (*)();
    using SetFlags = DWORD (*)(DWORD, DWORD);

    QDir profiles;
    HMODULE library = nullptr;
    LoadProfile loadProfile = nullptr;
    SaveProfile saveProfile = nullptr;
    GetProperty getProperty = nullptr;
    SetProperty setProperty = nullptr;
    UpdateProfiles updateProfiles = nullptr;
    GetFlags getFlags = nullptr;
    SetFlags setFlags = nullptr;
};
#endif
}

RtssSharedMemoryClient::RtssSharedMemoryClient(const QString& name, const QString& owner)
    : mappingName(name), ownerId(owner.toUtf8().left(255))
{
}

QString RtssSharedMemoryClient::installationDirectory() const
{
#ifdef Q_OS_WIN
    const QStringList registryKeys = {
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Unwinder\\RTSS"),
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Unwinder\\RTSS")
    };
    for (const QString& key : registryKeys) {
        QSettings registry(key, QSettings::NativeFormat);
        for (const QString& valueName : {QStringLiteral("InstallDir"), QStringLiteral("InstallPath")}) {
            const auto directory = QDir::cleanPath(QDir::fromNativeSeparators(registry.value(valueName).toString()));
            if (isTrustedInstallationDirectory(directory)) return directory;
        }
    }
    for (const auto* id : {&FOLDERID_ProgramFilesX86, &FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX64}) {
        const auto root = FrameLabAuthorization::knownFolder(*id);
        if (root.isEmpty()) continue;
        const auto directory = root + "/RivaTuner Statistics Server";
        if (isTrustedInstallationDirectory(directory)) return directory;
    }
#endif
    return {};
}

bool RtssSharedMemoryClient::isTrustedInstallationDirectory(const QString& path)
{
#ifdef Q_OS_WIN
    const auto directory = trustedDirectory(path);
    return !directory.isEmpty() && protectedImage(directory + "/RTSS.exe");
#else
    Q_UNUSED(path);
    return false;
#endif
}

QString RtssSharedMemoryClient::executablePath() const
{
    const QString directory = installationDirectory();
    return directory.isEmpty() ? QString{} : QDir(directory).filePath("RTSS.exe");
}

QString RtssSharedMemoryClient::installedVersion() const
{
    const QFileInfo info(executablePath());
#ifdef Q_OS_WIN
    if (!info.exists()) return {};
    using GetSize = DWORD (WINAPI*)(LPCWSTR, LPDWORD);
    using GetInfo = BOOL (WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID);
    using Query = BOOL (WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT);
    static const HMODULE versionLibrary = LoadLibraryExW(L"version.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!versionLibrary) return QStringLiteral("已安装");
    const auto getSize = reinterpret_cast<GetSize>(GetProcAddress(versionLibrary, "GetFileVersionInfoSizeW"));
    const auto getInfo = reinterpret_cast<GetInfo>(GetProcAddress(versionLibrary, "GetFileVersionInfoW"));
    const auto query = reinterpret_cast<Query>(GetProcAddress(versionLibrary, "VerQueryValueW"));
    if (!getSize || !getInfo || !query) return QStringLiteral("已安装");
    DWORD unused = 0;
    const std::wstring path = info.absoluteFilePath().toStdWString();
    const DWORD size = getSize(path.c_str(), &unused);
    QByteArray data(static_cast<int>(size), Qt::Uninitialized);
    VS_FIXEDFILEINFO* version = nullptr;
    UINT versionSize = 0;
    if (size && getInfo(path.c_str(), 0, size, data.data())
        && query(data.data(), L"\\", reinterpret_cast<void**>(&version), &versionSize)
        && versionSize >= sizeof(VS_FIXEDFILEINFO)) {
        return QString("%1.%2.%3.%4")
            .arg(HIWORD(version->dwFileVersionMS)).arg(LOWORD(version->dwFileVersionMS))
            .arg(HIWORD(version->dwFileVersionLS)).arg(LOWORD(version->dwFileVersionLS));
    }
#endif
    return info.exists() ? QStringLiteral("已安装") : QString{};
}

bool RtssSharedMemoryClient::isInstalled() const { return !executablePath().isEmpty(); }

bool RtssSharedMemoryClient::isRunning() const
{
#ifdef Q_OS_WIN
    MappingView view(mappingName, FILE_MAP_READ);
    RtssHeader snapshot{};
    return view.snapshot(snapshot);
#else
    return false;
#endif
}

bool RtssSharedMemoryClient::launch(QString* error) const
{
    if (isRunning()) return true;
    const QString program = executablePath();
    if (program.isEmpty()) {
        if (error) *error = QStringLiteral("未找到 RTSS 安装。请先安装 RivaTuner Statistics Server。");
        return false;
    }
    QProcess process;
    process.setProgram(program);
    process.setWorkingDirectory(QFileInfo(program).absolutePath());
#ifdef Q_OS_WIN
    wchar_t system[MAX_PATH];
    const auto size = GetSystemDirectoryW(system, MAX_PATH);
    if (!size || size >= MAX_PATH || !protectedDependencies(process.workingDirectory())) {
        if (error) *error = QStringLiteral("RTSS 程序或其依赖文件未通过权限检查。");
        return false;
    }
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("PATH", QString::fromWCharArray(system, int(size)));
    environment.remove("__COMPAT_LAYER");
    process.setProcessEnvironment(environment);
#endif
    if (!process.startDetached()) {
        if (error) *error = QStringLiteral("无法启动 RTSS：%1").arg(program);
        return false;
    }
    return true;
}

bool RtssSharedMemoryClient::configureGlobalCompatibility(QString* error) const
{
#ifdef Q_OS_WIN
    const QString directory = installationDirectory();
    if (directory.isEmpty()) {
        if (error) *error = QStringLiteral("未找到 RTSS 安装。");
        return false;
    }
    RtssProfileApi profileApi(directory);
    return profileApi.ensureGlobalCompatibility(error);
#else
    if (error) *error = QStringLiteral("RTSS 仅支持 Windows。");
    return false;
#endif
}

RtssOsdProfileState RtssSharedMemoryClient::osdProfile(const QString& processName, QString* error) const
{
#ifdef Q_OS_WIN
    const QString directory = installationDirectory();
    if (!directory.isEmpty()) return RtssProfileApi(directory).readOsdProfile(processName, error);
    if (error) *error = QStringLiteral("未找到 RTSS 安装。");
#else
    Q_UNUSED(processName)
    if (error) *error = QStringLiteral("RTSS 仅支持 Windows。");
#endif
    return {};
}

QVector<RtssFrameLimitProfile> RtssSharedMemoryClient::frameLimitProfiles() const
{
    QVector<RtssFrameLimitProfile> result;
#ifdef Q_OS_WIN
    const QString directory = installationDirectory();
    if (directory.isEmpty()) return result;
    const QDir profiles(QDir(directory).filePath("Profiles"));
    const auto files = profiles.entryList({"*.exe", "*.exe.cfg"}, QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase);
    if (files.isEmpty()) return result;
    const RtssProfileApi api(directory);
    QStringList names;
    for (QString name : files) {
        if (name.endsWith(".cfg", Qt::CaseInsensitive)) name.chop(4);
        if (!applicationProfileName(name) || names.contains(name, Qt::CaseInsensitive)) continue;
        names.append(name);
        QFile file(applicationProfilePath(profiles, name));
        if (!file.open(QIODevice::ReadOnly)) continue;
        const QByteArray data = file.readAll();
        if (file.error() != QFileDevice::NoError || withoutFrameLimit(data) == data) continue;
        result.append({name, api.readFrameLimit(name, nullptr)});
    }
#endif
    return result;
}

RtssFrameLimit RtssSharedMemoryClient::frameLimit(const QString& processName, QString* error) const
{
#ifdef Q_OS_WIN
    const QString directory = installationDirectory();
    if (!directory.isEmpty()) return RtssProfileApi(directory).readFrameLimit(processName, error);
    if (error) *error = QStringLiteral("未找到 RTSS 安装。请使用 Frame Lab 安装程序补装 RTSS。");
#else
    Q_UNUSED(processName);
    if (error) *error = QStringLiteral("RTSS 仅支持 Windows。");
#endif
    return {};
}

bool RtssSharedMemoryClient::setFrameLimit(const QString& processName, quint32 numerator, quint32 denominator,
                                         QString* error, std::optional<RtssFrameLimitMode> mode) const
{
#ifdef Q_OS_WIN
    const QString directory = installationDirectory();
    if (!directory.isEmpty()) return RtssProfileApi(directory).saveFrameLimit(processName, numerator, denominator, error, mode);
    if (error) *error = QStringLiteral("未找到 RTSS 安装。请使用 Frame Lab 安装程序补装 RTSS。");
#else
    Q_UNUSED(processName);
    Q_UNUSED(numerator);
    Q_UNUSED(denominator);
    Q_UNUSED(mode);
    if (error) *error = QStringLiteral("RTSS 仅支持 Windows。");
#endif
    return false;
}

bool RtssSharedMemoryClient::removeFrameLimit(const QString& processName, QString* error) const
{
#ifdef Q_OS_WIN
    const QString directory = installationDirectory();
    if (!directory.isEmpty()) return RtssProfileApi(directory).removeFrameLimit(processName, error);
    if (error) *error = QStringLiteral("未找到 RTSS 安装。");
#else
    Q_UNUSED(processName);
    if (error) *error = QStringLiteral("RTSS 仅支持 Windows。");
#endif
    return false;
}

bool RtssSharedMemoryClient::enableOsdVisibility(QString* error) const
{
#ifdef Q_OS_WIN
    const QString directory = installationDirectory();
    if (!directory.isEmpty()) return RtssProfileApi(directory).enableVisibility(error);
    if (error) *error = QStringLiteral("未找到 RTSS 安装。");
#else
    if (error) *error = QStringLiteral("RTSS 仅支持 Windows。");
#endif
    return false;
}

bool RtssSharedMemoryClient::publish(const QString& text, QString* error, bool* temporarilyBusy) const
{
    if (temporarilyBusy) *temporarilyBusy = false;
#ifdef Q_OS_WIN
    MappingView view(mappingName, FILE_MAP_ALL_ACCESS);
    RtssHeader layout{};
    if (!view.snapshot(layout)) {
        if (error) *error = QStringLiteral("RTSS 共享内存尚未就绪。");
        return false;
    }
    RtssHeader* header = view.header();
    // 检查和认领插槽必须在同一个写锁中，不能先写 owner 再尝试加锁。
    if (!acquireWriteLock(header)) {
        if (temporarilyBusy) *temporarilyBusy = true;
        if (error) *error = QStringLiteral("RTSS 正在刷新 OSD，本次更新已跳过。");
        return false;
    }
    struct Unlock { RtssHeader* header; ~Unlock() { releaseWriteLock(header); } } unlock{header};
    const QByteArray utf8 = text.toUtf8();
    for (DWORD pass = 0; pass < 2; ++pass) {
        for (DWORD index = 1; index < layout.osdArraySize; ++index) {
            unsigned char* entry = view.bytes() + layout.osdArrayOffset
                + static_cast<qsizetype>(index) * layout.osdEntrySize;
            char* owner = reinterpret_cast<char*>(entry + osdOwnerOffset);
            if (pass == 1 && owner[0] == '\0') {
                std::memset(owner, 0, osdOwnerCapacity);
                std::memcpy(owner, ownerId.constData(), static_cast<size_t>(ownerId.size()));
            }
            if (std::strncmp(owner, ownerId.constData(), osdOwnerCapacity) != 0) continue;
            const bool extended = layout.version >= 0x00020007
                && layout.osdEntrySize >= osdExtendedOffset + osdExtendedCapacity;
            // SDK新客户端在V2.20起使用Ex2。必须同时验证跨度，不能按版本越界写。
            const bool extended2 = layout.version >= 0x00020014
                && layout.osdEntrySize >= osdExtended2Offset + osdExtended2Capacity;
            char* destination = reinterpret_cast<char*>(entry + (extended2 ? osdExtended2Offset
                : extended ? osdExtendedOffset : osdTextOffset));
            const qsizetype capacity = extended2 ? osdExtended2Capacity
                : extended ? osdExtendedCapacity : osdLegacyCapacity;
            std::memset(destination, 0, static_cast<size_t>(capacity));
            const qsizetype length = qMin(capacity - 1, utf8.size());
            std::memcpy(destination, utf8.constData(), static_cast<size_t>(length));
            ++header->osdFrame;
            return true;
        }
    }
    if (error) *error = QStringLiteral("RTSS 没有可用的第三方 OSD 插槽。");
#else
    Q_UNUSED(text)
    if (error) *error = QStringLiteral("RTSS 仅支持 Windows。");
#endif
    return false;
}

bool RtssSharedMemoryClient::clear(QString* error) const
{
#ifdef Q_OS_WIN
    MappingView view(mappingName, FILE_MAP_ALL_ACCESS);
    if (!view.valid()) return true;
    RtssHeader* header = view.header();
    RtssHeader layout{};
    if (!view.snapshot(layout)) {
        if (error) *error = QStringLiteral("RTSS 共享内存格式无效。");
        return false;
    }
    if (!acquireWriteLock(header)) { if(error)*error="RTSS 正在刷新 OSD，清理稍后重试。"; return false; }
    for (DWORD index = 1; index < layout.osdArraySize; ++index) {
        unsigned char* entry = view.bytes() + layout.osdArrayOffset
            + static_cast<qsizetype>(index) * layout.osdEntrySize;
        const char* owner = reinterpret_cast<const char*>(entry + osdOwnerOffset);
        if (std::strncmp(owner, ownerId.constData(), osdOwnerCapacity) == 0) {
            std::memset(entry, 0, layout.osdEntrySize);
            ++header->osdFrame;
        }
    }
    releaseWriteLock(header);
#else
    Q_UNUSED(error)
#endif
    return true;
}

QVector<RtssApplicationInfo> RtssSharedMemoryClient::applications(QString* error) const
{
    QVector<RtssApplicationInfo> result;
#ifdef Q_OS_WIN
    MappingView view(mappingName, FILE_MAP_READ);
    RtssHeader* header = view.valid() ? view.header() : nullptr;
    RtssHeader layout{};
    if (!view.snapshot(layout)) {
        if (error) *error = QStringLiteral("RTSS 未运行或应用列表不可用。");
        return result;
    }
    for (DWORD index = 0; index < layout.appArraySize; ++index) {
        const auto* entry = reinterpret_cast<const RtssAppPrefix*>(view.bytes() + layout.appArrayOffset
            + static_cast<qsizetype>(index) * layout.appEntrySize);
        if (!entry->processId || !entry->name[0]) continue;
        RtssApplicationInfo info;
        info.processId = entry->processId;
        // RTSS 的真实条目通常保存完整路径，而合成数据和部分旧版本只保存文件名。
        // 统一成 exe 文件名，才能和窗口枚举得到的进程名稳定匹配。
        const QString rtssName = QString::fromLocal8Bit(
            entry->name, static_cast<int>(strnlen_s(entry->name, MAX_PATH)));
        info.executableName = QFileInfo(rtssName).fileName();
        info.graphicsApi = apiName(entry->flags);
        info.foreground = header->version >= 0x00020010
            && entry->processId == header->lastForegroundProcessId;
        info.frameTimeMicroseconds = entry->frameTime;
        info.sampleStartMs = entry->time0;
        info.sampleEndMs = entry->time1;
        info.sampleFrames = entry->frames;
        if (layout.appEntrySize >= sizeof(RtssAppOsdPrefix)) {
            info.osdFrame = reinterpret_cast<const RtssAppOsdPrefix*>(entry)->frame;
            info.osdFrameAvailable = true;
        }
        result.append(info);
    }
#else
    Q_UNUSED(error)
#endif
    return result;
}
