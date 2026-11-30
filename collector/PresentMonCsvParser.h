#pragma once

#include "core/FrameData.h"
#include "core/DisplayedFrame.h"

#include <QString>

/*
 * PresentMonCsvParser
 *
 * 负责把 PresentMon 输出的 CSV 文本
 * 转换成项目内部统一使用的 FrameData。
 *
 * 这个类只负责解析数据，
 * 不负责启动 PresentMon、管理进程或更新界面。
 * 原始提交帧和屏幕显示事件分别解析。旧版 CSV 只提供原始提交帧。
 */

class PresentMonCsvParser
{
public:
    /*
     * 读取 PresentMon CSV 的标题行，
     * 找到 MsBetweenPresents 所在的列。
     *
     * 找到目标列时返回 true，
     * 标题无效时返回 false。
     */

    bool setHeader(const QString& headerLine);
    // 指定目标时身份列必须存在；不把不明身份的行退化成“按名字兼容”。
    void setTargetProcess(quint32 processId) { expectedProcessId=processId; }

    /*
     * 把一行 PresentMon CSV 数据转换成 FrameData。
     *
     * 转换成功时：
     * 1. 把结果写入 outputFrame；
     * 2. 返回 true。
     *
     * 数据缺失、为 NA 或帧时间无效时返回 false。
     */

    bool parseFrame(
        const QString& dataLine,
        FrameData& outputFrame);
    struct Row {
        quint32 pid = 0;
        QString chain;
        double frameTimeMs = 0.0;
        double presentTimeMs = -1.0;
        double screenTimeMs = -1.0;
        bool generated = false;
        double pcLatencyMs = -1.0;
        double presentLatencyMs = -1.0;
    };
    bool inspectRow(const QString& line, Row& row) const;
    bool acceptRow(const Row& row, FrameData& frame, DisplayedFrame& displayed);
    // 只读观察身份，不锁定流、不消耗序号；供采集器在预热期比较交换链活跃度。
    bool inspectFrame(const QString& line, quint32& pid, QString& chain, double& time) const;
    bool hasSwapChainIdentity() const { return processIdColumnIndex >= 0 && swapChainColumnIndex >= 0; }
    void selectSwapChain(quint32 pid, const QString& chain);

private:
    /*
     * MsBetweenPresents 在 CSV 行中的列序号。
     *
     * -1 表示还没有读取到有效标题。
     */
    int frameTimeColumnIndex = -1;
    // 有身份列时锁定首个有效 PID 和交换链，防止同名多实例/多个交换链混算。
    int processIdColumnIndex = -1;
    int swapChainColumnIndex = -1;
    int presentTimeColumnIndex = -1;
    int screenTimeColumnIndex = -1;
    int pcLatencyColumnIndex = -1;
    int presentLatencyColumnIndex = -1;
    int frameTypeColumnIndex = -1;
    double lastAppPresentMs = -1.0;
    double lastScreenTimeMs = -1.0;
    quint32 selectedProcessId = 0;
    quint32 expectedProcessId = 0;
    QString selectedSwapChain;

    /*
     * 为成功解析的 FrameData 生成连续帧序号。
     */
    double nextFrameIndex = 0.0;
};
