#pragma once
#include <QString>

struct MySqlConnectionSettings
{
    QString host = "127.0.0.1";
    int port = 3306;
    QString database = "frame_lab";
    QString user;
    QString password;
    // Windows DPAPI 绑定当前登录用户保存；不写明文密码，root 不允许持久化。
    bool saveProtected(QString* error = nullptr, const QString& path = QString()) const;
    static bool loadProtected(MySqlConnectionSettings& output, const QString& path = QString());
    static QString defaultPath();
};
