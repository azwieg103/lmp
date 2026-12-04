// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

namespace lmp {

// Every word in the query must appear in some field. An empty query matches.
inline bool matchesQuery(const QStringList &fields, const QString &query)
{
    const QStringList tokens = query.simplified().toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (tokens.isEmpty()) {
        return true;
    }
    QString haystack;
    for (const QString &field : fields) {
        if (!haystack.isEmpty()) {
            haystack.append(QLatin1Char(' '));
        }
        haystack.append(field.toLower());
    }
    for (const QString &token : tokens) {
        if (!haystack.contains(token)) {
            return false;
        }
    }
    return true;
}

} // namespace lmp
