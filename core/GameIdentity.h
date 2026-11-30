#pragma once

#include <QStringList>

namespace GameIdentity {
inline const QStringList& counterStrike2Aliases()
{
    static const QStringList aliases{"cs2", "反恐精英2", "反恐精英 2", "反恐精英：全球攻势"};
    return aliases;
}

inline QString key(const QString& name)
{
    const auto normalized = name.trimmed().toCaseFolded();
    if (counterStrike2Aliases().contains(normalized)) return QStringLiteral("counter-strike 2");
    return normalized == "unknown" ? QString{} : normalized;
}
}
