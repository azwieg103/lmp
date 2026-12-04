// SPDX-License-Identifier: GPL-3.0-or-later

#include "MediaLibrary.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QStandardPaths>

namespace lmp {
namespace {

QString fallbackHome(const QString &name)
{
    return QDir::homePath() + QLatin1Char('/') + name;
}

QString standardFolder(QStandardPaths::StandardLocation location, const QString &fallbackName)
{
    const QString path = QStandardPaths::writableLocation(location);
    return path.isEmpty() ? fallbackHome(fallbackName) : path;
}

bool extensionMatches(const QString &path, const QStringList &extensions)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    return extensions.contains(suffix);
}

bool insideRoot(const QString &root, const QString &candidate, bool allowSubfolders)
{
    if (root.trimmed().isEmpty()) {
        return false;
    }
    const QFileInfo info(candidate);
    if (!info.exists() || !info.isFile() || info.isSymLink() || info.fileName().startsWith(QLatin1Char('.'))) {
        return false;
    }
    const QString rootPath = QDir(root).absolutePath();
    const QString filePath = info.absoluteFilePath();
    if (allowSubfolders) {
        return filePath == rootPath || filePath.startsWith(rootPath + QLatin1Char('/'));
    }
    return info.absolutePath() == rootPath;
}

} // namespace

QStringList pictureExtensions()
{
    return {QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("gif"),
            QStringLiteral("webp"), QStringLiteral("bmp"), QStringLiteral("tif"), QStringLiteral("tiff")};
}

QStringList videoExtensions()
{
    return {QStringLiteral("mp4"), QStringLiteral("m4v"), QStringLiteral("mkv"), QStringLiteral("webm"),
            QStringLiteral("avi"), QStringLiteral("mov"), QStringLiteral("wmv"), QStringLiteral("mpg"),
            QStringLiteral("mpeg")};
}

bool isPicturePath(const QString &path)
{
    return extensionMatches(path, pictureExtensions());
}

bool isVideoPath(const QString &path)
{
    return extensionMatches(path, videoExtensions());
}

QString defaultPicturesFolder()
{
    return standardFolder(QStandardPaths::PicturesLocation, QStringLiteral("Pictures"));
}

QString defaultVideosFolder()
{
    return standardFolder(QStandardPaths::MoviesLocation, QStringLiteral("Videos"));
}

QString resolveMediaFolder(const QString &configured, bool pictures)
{
    const QString trimmed = configured.trimmed();
    if (!trimmed.isEmpty()) {
        return QFileInfo(trimmed).absoluteFilePath();
    }
    return pictures ? defaultPicturesFolder() : defaultVideosFolder();
}

QStringList listMediaFiles(const QString &root, const QStringList &extensions, bool recursive)
{
    QStringList found;
    const QFileInfo rootInfo(root);
    if (!rootInfo.exists() || !rootInfo.isDir() || rootInfo.isSymLink()) {
        return found;
    }
    if (!recursive) {
        const QFileInfoList files = QDir(root).entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo &info : files) {
            if (info.isSymLink() || info.fileName().startsWith(QLatin1Char('.'))) {
                continue;
            }
            if (extensionMatches(info.fileName(), extensions)) {
                found.append(info.absoluteFilePath());
            }
        }
        return found;
    }
    QDirIterator it(root, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        if (info.isSymLink() || info.fileName().startsWith(QLatin1Char('.'))) {
            continue;
        }
        if (extensionMatches(info.fileName(), extensions)) {
            found.append(info.absoluteFilePath());
        }
    }
    found.sort();
    return found;
}

bool mediaFileAllowed(const QString &candidate, const QString &picturesRoot, const QString &videosRoot,
                      bool videoSubfolders)
{
    if (isPicturePath(candidate) && insideRoot(picturesRoot, candidate, true)) {
        return true;
    }
    if (isVideoPath(candidate) && insideRoot(videosRoot, candidate, videoSubfolders)) {
        return true;
    }
    return false;
}

QString libraryMediaMime(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg")) {
        return QStringLiteral("image/jpeg");
    }
    if (ext == QLatin1String("png")) {
        return QStringLiteral("image/png");
    }
    if (ext == QLatin1String("gif")) {
        return QStringLiteral("image/gif");
    }
    if (ext == QLatin1String("webp")) {
        return QStringLiteral("image/webp");
    }
    if (ext == QLatin1String("bmp")) {
        return QStringLiteral("image/bmp");
    }
    if (ext == QLatin1String("tif") || ext == QLatin1String("tiff")) {
        return QStringLiteral("image/tiff");
    }
    if (ext == QLatin1String("mp4") || ext == QLatin1String("m4v") || ext == QLatin1String("mov")) {
        return QStringLiteral("video/mp4");
    }
    if (ext == QLatin1String("mkv")) {
        return QStringLiteral("video/x-matroska");
    }
    if (ext == QLatin1String("webm")) {
        return QStringLiteral("video/webm");
    }
    if (ext == QLatin1String("avi")) {
        return QStringLiteral("video/x-msvideo");
    }
    if (ext == QLatin1String("wmv")) {
        return QStringLiteral("video/x-ms-wmv");
    }
    if (ext == QLatin1String("mpg") || ext == QLatin1String("mpeg")) {
        return QStringLiteral("video/mpeg");
    }
    return QStringLiteral("application/octet-stream");
}

} // namespace lmp
