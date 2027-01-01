#pragma once

#include <QString>
#include <QStringList>

// Semantic version comparison for update checks.
// Accepts an optional leading "v"/"V", numeric dot-separated parts and an
// optional pre-release suffix ("-rc1", "-beta"). A pre-release sorts BEFORE
// the corresponding final release (1.0.0-rc1 < 1.0.0).
// Returns -1 when a < b, 0 when equal, +1 when a > b.
inline int compareVersionStrings(const QString &a, const QString &b)
{
    const auto split = [](const QString &raw) {
        QString s = raw.trimmed();
        if (s.startsWith(QLatin1Char('v')) || s.startsWith(QLatin1Char('V')))
            s.remove(0, 1);
        QString core = s;
        QString pre;
        const int dash = s.indexOf(QLatin1Char('-'));
        if (dash >= 0) {
            core = s.left(dash);
            pre = s.mid(dash + 1);
        }
        QStringList parts = core.split(QLatin1Char('.'), Qt::SkipEmptyParts);
        QList<int> nums;
        for (const QString &p : parts)
            nums.append(p.toInt());
        return qMakePair(nums, pre);
    };
    const auto pa = split(a);
    const auto pb = split(b);
    const int n = qMax(pa.first.size(), pb.first.size());
    for (int i = 0; i < n; ++i) {
        const int x = i < pa.first.size() ? pa.first.at(i) : 0;
        const int y = i < pb.first.size() ? pb.first.at(i) : 0;
        if (x != y)
            return x < y ? -1 : 1;
    }
    if (pa.second == pb.second)
        return 0;
    if (pa.second.isEmpty())
        return 1;  // a is final, b is pre-release
    if (pb.second.isEmpty())
        return -1;
    return pa.second < pb.second ? -1 : 1;
}
