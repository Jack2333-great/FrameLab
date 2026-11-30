#include "MySqlConnectionSettings.h"
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QDir>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <dpapi.h>
#endif

QString MySqlConnectionSettings::defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/mysql-connection.dat";
}
bool MySqlConnectionSettings::saveProtected(QString* error, const QString& path) const
{
    if (error) error->clear();
    if (user.isEmpty() || user.compare("root", Qt::CaseInsensitive) == 0) {
        if (error) *error = "请使用项目专用账号；不保存 root 凭据。";
        return false;
    }
    if (host.trimmed().isEmpty() || database != "frame_lab" || port < 1 || port > 65535) {
        if (error) *error = "连接地址、端口或项目库无效。";
        return false;
    }
#ifdef Q_OS_WIN
    QByteArray plain = QJsonDocument(QJsonObject{{"host",host},{"port",port},{"database",database},
        {"user",user},{"password",password}}).toJson(QJsonDocument::Compact);
    DATA_BLOB input{DWORD(plain.size()),reinterpret_cast<BYTE*>(plain.data())}, output{};
    const bool ok = CryptProtectData(&input, L"Frame Lab MySQL", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output);
    plain.fill('\0');
    if (!ok) { if (error) *error = "Windows 凭据加密失败。"; return false; }
    const QByteArray encrypted(reinterpret_cast<char*>(output.pbData), int(output.cbData));
    LocalFree(output.pbData);
    const QString target = path.isEmpty() ? defaultPath() : path;
    if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
        if (error) *error = "加密连接配置目录创建失败。";
        return false;
    }
    QSaveFile file(target);
    const bool saved = file.open(QIODevice::WriteOnly) && file.write(encrypted) == encrypted.size() && file.commit();
    if (!saved && error) *error = "加密连接配置写入失败。";
    return saved;
#else
    if (error) *error = "当前平台未实现安全凭据存储，不写入明文。";
    return false;
#endif
}
bool MySqlConnectionSettings::loadProtected(MySqlConnectionSettings& output, const QString& path)
{
#ifdef Q_OS_WIN
    QFile file(path.isEmpty() ? defaultPath() : path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 65536) return false;
    QByteArray bytes = file.readAll();
    DATA_BLOB input{DWORD(bytes.size()),reinterpret_cast<BYTE*>(bytes.data())}, decoded{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &decoded)) return false;
    QByteArray plain(reinterpret_cast<char*>(decoded.pbData), int(decoded.cbData));
    SecureZeroMemory(decoded.pbData, decoded.cbData); LocalFree(decoded.pbData);
    const auto document = QJsonDocument::fromJson(plain); plain.fill('\0');
    if (!document.isObject()) return false;
    const auto data = document.object();
    if (!data["host"].isString() || !data["database"].isString() || !data["user"].isString()
        || !data["password"].isString() || !data["port"].isDouble()) return false;
    MySqlConnectionSettings settings;
    settings.host = data["host"].toString(); settings.database = data["database"].toString();
    settings.user = data["user"].toString(); settings.password = data["password"].toString(); settings.port = data["port"].toInt();
    if (settings.user.isEmpty() || settings.user.compare("root",Qt::CaseInsensitive) == 0
        || settings.port < 1 || settings.port > 65535 || settings.database != "frame_lab") return false;
    output = settings;
    return true;
#else
    return false;
#endif
}
