#pragma once

#include <QString>
#include <QByteArray>

#include "BenchmarkSession.h"

/*
 * BenchmarkJsonExporter
 *
 * 负责把一次完整的 BenchmarkSession
 * 保存成 JSON 文件。
 *
 * 这个类只负责数据保存，
 * 不负责文件选择窗口和 MainWindow 界面。
 */

class BenchmarkJsonExporter{
public:
    BenchmarkJsonExporter()=default;
    // 文件导出和数据库保存共用同一份 JSON 编码规则。
    QByteArray serialize(const BenchmarkSession& session) const;

    /*
     * 把 BenchmarkSession 保存到指定 JSON 文件。
     *
     * session：
     * 需要保存的完整测试会话。
     *
     * filePath：
     * JSON 文件的完整保存路径。
     *
     * 返回值：
     * true 表示保存成功；
     * false 表示文件无法打开或写入失败。
     */

    bool exportSession(
        const BenchmarkSession& session,
        const QString& filePath
        )const;
};
