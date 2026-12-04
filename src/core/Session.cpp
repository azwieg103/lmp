// SPDX-License-Identifier: GPL-3.0-or-later

#include "Session.h"

namespace lmp {

QString widgetStyleName()
{
    return QStringLiteral("Fusion");
}

QStringList preferredAudioSinks()
{
    return {QStringLiteral("autoaudiosink"), QStringLiteral("pipewiresink"), QStringLiteral("pulsesink"),
            QStringLiteral("alsasink"), QStringLiteral("fakesink")};
}

bool videoSinkNeedsNativeWindow(const QString &factory)
{
    const QString name = factory.trimmed().toLower();
    return name == QLatin1String("xvimagesink") || name == QLatin1String("ximagesink")
        || name == QLatin1String("waylandsink") || name == QLatin1String("gtkwaylandsink")
        || name == QLatin1String("glimagesink") || name == QLatin1String("qml6glsink")
        || name == QLatin1String("qwidget6videosink") || name == QLatin1String("autovideosink");
}

} // namespace lmp
