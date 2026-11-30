#pragma once
#include <QJsonObject>
#include <QMap>
#include <QVariantList>
#include "BenchmarkSession.h"

// 系统信息只在记录开始时读取一次；读取失败留空，不用本机现状回填历史。
namespace BenchmarkEnvironmentSnapshot {
QMap<QString,QString> capture(const BenchmarkSession& environment,quint32 gamePid=0);
QMap<QString,QString> memoryConfiguration(const QByteArray& smbios);
bool decode(const QJsonValue& input,QMap<QString,QString>& output);
QVariantList rows(const QMap<QString,QString>& snapshot);
QJsonObject json(const QMap<QString,QString>& snapshot);
QMap<QString,QString> labels();
}
