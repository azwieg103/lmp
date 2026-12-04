// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

namespace lmp {

QString dataDirectory();
QString configDirectory();
QString cacheDirectory();
QString libraryDatabasePath();
bool ensureDirectory(const QString &path);

} // namespace lmp
