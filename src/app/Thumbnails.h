// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QString>

namespace lmp {

struct MediaPreview {
    QImage image;
    qint64 durationMs = 0;
};

// True when the file has a video stream. A discoverer failure returns false
// and never throws; audio playback can continue.
bool fileHasVideoStream(const QString &path);

// Picture files are scaled. Video files use a freedesktop thumbnail when one
// exists, otherwise a frame from about 10% of the duration. Failures return
// an empty image.
MediaPreview loadMediaPreview(const QString &path, const QString &cacheRoot, bool picture);

} // namespace lmp
