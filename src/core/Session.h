// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

namespace lmp {

// The same widget style on GNOME and KDE. Platform themes such as Breeze
// and Adwaita are not used for the player chrome.
QString widgetStyleName();

// Tried in order. autoaudiosink is omitted: on PipeWire it can insert a
// null element and abort inside playsink.
QStringList preferredAudioSinks();

// These sinks need a native window. They are not used on Wayland or X11.
bool videoSinkNeedsNativeWindow(const QString &factory);

} // namespace lmp
