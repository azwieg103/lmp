// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

namespace lmp {

QStringList pictureExtensions();
QStringList videoExtensions();
bool isPicturePath(const QString &path);
bool isVideoPath(const QString &path);

// Empty configured path means the XDG Pictures or Videos directory.
QString defaultPicturesFolder();
QString defaultVideosFolder();
QString resolveMediaFolder(const QString &configured, bool pictures);

// Lists matching files. recursive is false for the video library unless the
// user turns on subfolders. Hidden files and symlinks are skipped. Nothing
// in this function creates, deletes, or rewrites a source file.
QStringList listMediaFiles(const QString &root, const QStringList &extensions, bool recursive);

// A DLNA or viewer path is allowed only when it is a real file inside the
// configured pictures or videos directory.
bool mediaFileAllowed(const QString &candidate, const QString &picturesRoot, const QString &videosRoot,
                      bool videoSubfolders);

QString libraryMediaMime(const QString &path);

} // namespace lmp
