#pragma once

#include <QString>
#include <QByteArray>

#include "BenchmarkSession.h"

/*
 * BenchmarkJsonLoader
 *
 * 负责从 JSON 文件中读取一次完整的
 * BenchmarkSession。
 *
 * 这个类只负责读取和解析数据，
 * 不负责选择文件和更新 MainWindow 界面。
 */
class BenchmarkJsonLoader{
public:
    BenchmarkJsonLoader()=default;
    // 内存 JSON 仍经过原有严格检查；失败不覆盖输出 Session。
    bool parse(const QByteArray& jsonData, BenchmarkSession& session) const;
    /*
     * 从指定 JSON 文件加载 BenchmarkSession。
     *
     * filePath：
     * JSON 文件的完整路径。
     *
     * session：
     * 加载成功后，用于接收测试会话数据。
     *
     * 返回值：
     * true 表示读取并解析成功；
     * false 表示文件无法读取或 JSON 内容无效。
     */
    bool loadSession(
        const QString& filePath,
        BenchmarkSession& session
        )const;
    // 面向用户选择的文件入口；只接收当前 Frame Lab 格式或旧版兼容格式，并标记为导入记录。
    bool loadExportedSession(const QString& filePath,BenchmarkSession& session) const;
};
