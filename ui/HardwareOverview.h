#pragma once

#include <QJsonObject>
#include <QString>

// 硬件探测结果的展示模型；不修改 Benchmark 中冻结的测试环境。
struct HardwareOverview
{
    QString cpu, gpu, board, memory, network, storage, details;
    // 纯格式转换便于使用固定样本测试，不能把缺失值猜成真实硬件。
    static HardwareOverview fromJson(const QJsonObject& object);
    static QString windowsProbeCommand();
    // DXGI 使用 64 位显存字段，避免 Win32_VideoController.AdapterRAM 的 4 GB 截断。
    static QString graphicsAdapters();
};
