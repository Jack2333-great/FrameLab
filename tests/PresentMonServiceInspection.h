#pragma once

// 诊断专用：通过厂商公开 C API 读取已运行服务，不启停服务，不改权限或全局采样周期。
// ABI 根据 Intel PresentMon v2.5.1 的 PresentMonAPI.h；严格版本检查，不能把新版头盲配旧 DLL。
// https://github.com/GameTechDev/PresentMon/blob/v2.5.1/IntelPresentMon/PresentMonAPI2/PresentMonAPI.h
#include <QLibrary>
#include <QByteArray>
#include <QFileInfo>
#include <QThread>
#include <QElapsedTimer>
#include <array>
#include <cstdint>
#include <vector>
#include <cstring>
#include <cmath>
#include <iostream>

namespace serviceInspection {
struct ApiVersion {
    uint16_t major, minor, patch;
    char tag[22], hash[8], config[4];
};
struct QueryElement {
    int metric, stat;
    uint32_t deviceId, arrayIndex;
    uint64_t dataOffset, dataSize;
};
static_assert(sizeof(ApiVersion) == 40 && sizeof(QueryElement) == 32);
using GetVersion = int (*)(ApiVersion*);
using OpenSession = int (*)(void**, const char*);
using CloseSession = int (*)(void*);
using TrackProcess = int (*)(void*, uint32_t);
using RegisterQuery = int (*)(void*, void**, QueryElement*, uint64_t, uint32_t*);
using ConsumeFrames = int (*)(void*, uint32_t, uint8_t*, uint32_t*);
using FreeQuery = int (*)(void*);

inline int inspect(const QString& dllPath, const QByteArray& pipe, uint32_t pid, int seconds)
{
    if (!QFileInfo(dllPath).isAbsolute() || !QFileInfo::exists(dllPath)
        || !pid || seconds < 1 || seconds > 30) return 2;
    QLibrary api(dllPath);
    if (!api.load()) {
        std::cout << "SERVICE_API_LOAD_ERROR " << api.errorString().toStdString() << std::endl;
        return 3;
    }
    const auto versionFn = reinterpret_cast<GetVersion>(api.resolve("pmGetApiVersion"));
    const auto open = reinterpret_cast<OpenSession>(api.resolve("pmOpenSessionWithPipe"));
    const auto close = reinterpret_cast<CloseSession>(api.resolve("pmCloseSession"));
    const auto start = reinterpret_cast<TrackProcess>(api.resolve("pmStartTrackingProcess"));
    const auto stop = reinterpret_cast<TrackProcess>(api.resolve("pmStopTrackingProcess"));
    const auto registerQuery = reinterpret_cast<RegisterQuery>(api.resolve("pmRegisterFrameQuery"));
    const auto consume = reinterpret_cast<ConsumeFrames>(api.resolve("pmConsumeFrames"));
    const auto freeQuery = reinterpret_cast<FreeQuery>(api.resolve("pmFreeFrameQuery"));
    if (!versionFn || !open || !close || !start || !stop || !registerQuery || !consume || !freeQuery) return 4;
    ApiVersion version{};
    const int versionStatus = versionFn(&version);
    std::cout << "SERVICE_API_VERSION STATUS " << versionStatus << " VERSION "
        << version.major << '.' << version.minor << '.' << version.patch << std::endl;
    // 验证过的查询枚举/结构仅来自3.3；未知版本不继续发送查询，更不尝试猜协议。
    if (versionStatus || version.major != 3 || version.minor != 3) return 5;
    void* session = nullptr;
    const int opened = open(&session, pipe.constData());
    std::cout << "SERVICE_OPEN STATUS " << opened << std::endl;
    if (opened || !session) return 6;
    const int tracked = start(session, pid);
    std::cout << "SERVICE_TRACK PID " << pid << " STATUS " << tracked << std::endl;
    if (tracked) { close(session); return 7; }
    // C API 枚举：swap-chain=1，CPU start QPC=7，CPU frame time=8，present mode=20。
    std::array<QueryElement, 4> elements{{{1, 0, 0, 0, 0, 0}, {7, 0, 0, 0, 0, 0},
                                       {8, 0, 0, 0, 0, 0}, {20, 0, 0, 0, 0, 0}}};
    void* query = nullptr; uint32_t stride = 0;
    const int registered = registerQuery(session, &query, elements.data(), elements.size(), &stride);
    std::cout << "SERVICE_QUERY STATUS " << registered << " STRIDE " << stride << std::endl;
    bool validLayout = !registered && query && stride > 0 && stride <= 4096;
    const std::array<uint64_t, 4> sizes{8, 8, 8, 4};
    for (size_t i = 0; i < elements.size(); ++i) {
        validLayout &= elements[i].dataOffset <= stride && elements[i].dataSize == sizes[i]
            && elements[i].dataSize <= stride - elements[i].dataOffset;
    }
    if (!validLayout) {
        if (query) freeQuery(query);
        stop(session, pid); close(session); return 8;
    }
    std::vector<uint8_t> blobs(size_t(stride) * 1024);
    uint64_t total = 0, positive = 0, lastQpc = 0;
    std::array<uint64_t, 16> modes{};
    QElapsedTimer clock; clock.start();
    int consumeStatus = 0;
    while (clock.elapsed() < seconds * 1000) {
        uint32_t frames = 1024;
        consumeStatus = consume(query, pid, blobs.data(), &frames);
        if (consumeStatus || frames > 1024) break;
        for (uint32_t n = 0; n < frames; ++n) {
            const auto* base = blobs.data() + size_t(n) * stride;
            uint64_t swap = 0, qpc = 0; double ms = 0; uint32_t mode = 0;
            std::memcpy(&swap, base + elements[0].dataOffset, sizeof(swap));
            std::memcpy(&qpc, base + elements[1].dataOffset, sizeof(qpc));
            std::memcpy(&ms, base + elements[2].dataOffset, sizeof(ms));
            std::memcpy(&mode, base + elements[3].dataOffset, sizeof(mode));
            ++total; if (std::isfinite(ms) && ms > 0) ++positive;
            if (mode < modes.size()) ++modes[mode];
            if (n == frames - 1) std::cout << "SERVICE_FRAME SWAP " << std::hex << swap << std::dec
                << " QPC " << qpc << " MS " << ms << " PRESENT_MODE " << mode << std::endl;
            lastQpc = qpc;
        }
        QThread::msleep(100);
    }
    std::cout << "SERVICE_RESULT FRAMES " << total << " POSITIVE " << positive
        << " LAST_QPC " << lastQpc << " CONSUME_STATUS " << consumeStatus << std::endl;
    for (size_t i = 0; i < modes.size(); ++i) if (modes[i])
        std::cout << "SERVICE_MODE " << i << " COUNT " << modes[i] << std::endl;
    std::cout << "SERVICE_FREE " << freeQuery(query) << " STOP " << stop(session, pid)
        << " CLOSE " << close(session) << std::endl;
    return consumeStatus || !positive ? 9 : 0;
}
}
