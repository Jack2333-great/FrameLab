#pragma once

#include <QString>

#include "BenchmarkSession.h"

/*
 * BenchmarkCsvExporter
 *
 * 负责把一次 BenchmarkSession 导出为 CSV 文件。
 *
 * 当前只负责数据导出，
 * 不负责弹出文件选择窗口，也不依赖 MainWindow。
 */

class BenchmarkCsvExporter{
public:
    BenchmarkCsvExporter()=default;

/*
 * 把一次测试会话导出到指定文件。
 *
 * session：
 * 需要导出的测试会话。
 *
 * filePath：
 * CSV 文件的完整保存路径。
 *
 * 返回值：
 * true 表示导出成功；
 * false 表示文件无法打开或写入失败。
    */
    bool exportSession(
        const BenchmarkSession& session,
        const QString& filePath
        ) const;

private:
    /*
     * 处理 CSV 中的字符串。
     *
     * 如果字符串包含逗号、双引号或换行，
     * 经过处理后仍然可以被正确读取。
     */
    static QString escapeCsvField(const QString& value);
};
