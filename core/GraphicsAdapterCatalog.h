#pragma once
#include <QString>
#include <QList>

// 只读显卡目录；不改变驱动、Windows 图形首选项或游戏实际使用的设备。
struct GraphicsAdapterInfo
{
    enum Kind { Unknown, Discrete, Integrated };
    QString name;
    Kind kind = Unknown;
    bool hardware = true;
    bool virtualDisplay = false;
};

namespace GraphicsAdapterCatalog {
// 返回独显优先的真实图形适配器；探测不可用时返回空列表，由界面显示 Unknown。
QList<GraphicsAdapterInfo> detect();
// 公共筛选策略也供自动回归使用；同名重复显示输出只保留一个选项。
QList<GraphicsAdapterInfo> selectable(const QList<GraphicsAdapterInfo>& adapters);
}
