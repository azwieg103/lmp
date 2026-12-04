// SPDX-License-Identifier: GPL-3.0-or-later

#include "Paths.h"

#include <QDir>
#include <QStandardPaths>

namespace lmp {
namespace {

QString xdgOr(const char *envName, QStandardPaths::StandardLocation location, const QString &fallbackTail)
{
    const QByteArray overrideValue = qgetenv(envName);
    if (!overrideValue.isEmpty()) {
        return QString::fromLocal8Bit(overrideValue);
    }
    QString base = QStandardPaths::writableLocation(location);
    if (base.isEmpty()) {
        base = QDir::homePath() + fallbackTail;
    }
    return base + QStringLiteral("/lmp");
}

} // namespace

QString dataDirectory()
{
    const QByteArray overrideValue = qgetenv("LMP_DATA_DIR");
    if (!overrideValue.isEmpty()) {
        return QString::fromLocal8Bit(overrideValue);
    }
    QString base = qEnvironmentVariable("XDG_DATA_HOME");
    if (base.isEmpty()) {
        base = QDir::homePath() + QStringLiteral("/.local/share");
    }
    return base + QStringLiteral("/lmp");
}

QString configDirectory()
{
    return xdgOr("LMP_CONFIG_DIR", QStandardPaths::GenericConfigLocation, QStringLiteral("/.config"));
}

QString cacheDirectory()
{
    const QByteArray overrideValue = qgetenv("LMP_CACHE_DIR");
    if (!overrideValue.isEmpty()) {
        return QString::fromLocal8Bit(overrideValue);
    }
    QString base = qEnvironmentVariable("XDG_CACHE_HOME");
    if (base.isEmpty()) {
        base = QDir::homePath() + QStringLiteral("/.cache");
    }
    return base + QStringLiteral("/lmp");
}

QString libraryDatabasePath()
{
    return dataDirectory() + QStringLiteral("/library.db");
}

bool ensureDirectory(const QString &path)
{
    return QDir().mkpath(path);
}

} // namespace lmp
