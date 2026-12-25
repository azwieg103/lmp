// SPDX-License-Identifier: GPL-3.0-or-later

#include "MediaLibrary.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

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

bool pathInsideRoot(const QString &rootPath, const QString &filePath, bool allowSubfolders)
{
    if (allowSubfolders) {
        return filePath == rootPath || filePath.startsWith(rootPath + QLatin1Char('/'));
    }
    return QFileInfo(filePath).absolutePath() == rootPath;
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
    // Compare both the requested path and the resolved path so a symlinked
    // subdirectory cannot expose a file that lives outside the media root.
    const QString rootPath = QDir(root).absolutePath();
    const QString filePath = info.absoluteFilePath();
    if (!pathInsideRoot(rootPath, filePath, allowSubfolders)) {
        return false;
    }
    const QString rootCanon = QFileInfo(root).canonicalFilePath();
    const QString fileCanon = info.canonicalFilePath();
    if (rootCanon.isEmpty() || fileCanon.isEmpty() || !QFileInfo(rootCanon).isDir()) {
        return false;
    }
    return pathInsideRoot(rootCanon, fileCanon, allowSubfolders);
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
            QStringLiteral("mpeg"), QStringLiteral("ts"), QStringLiteral("m2ts"), QStringLiteral("mts"),
            QStringLiteral("vob"), QStringLiteral("divx"), QStringLiteral("ogv"), QStringLiteral("flv"),
            QStringLiteral("asf"), QStringLiteral("3gp")};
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

QStringList indexMediaFiles(const QString &cacheRoot, const QString &root, const QStringList &extensions, bool recursive)
{
    if (root.isEmpty()) return {};
    const QString absoluteRoot = QDir(root).absolutePath();
    const auto key = QCryptographicHash::hash(
        (absoluteRoot + QLatin1Char('|') + extensions.join(QLatin1Char(',')) + QString::number(recursive)).toUtf8(),
        QCryptographicHash::Sha256).toHex();
    const QDir cache(cacheRoot);
    const QString indexPath = cache.filePath(QStringLiteral("media-index/") + QString::fromLatin1(key) + QStringLiteral(".json"));
    QFile previous(indexPath);
    QJsonObject existing;
    if (previous.open(QIODevice::ReadOnly)) existing = QJsonDocument::fromJson(previous.readAll()).object();
    previous.close();

    QJsonObject updated;
    QStringList pending{absoluteRoot};
    QStringList found;
    while (!pending.isEmpty()) {
        const QString path = pending.takeLast();
        const QFileInfo directory(path);
        if (!directory.isDir() || directory.isSymLink() || !directory.isReadable()) continue;
        const QString revision = QString::number(directory.lastModified().toMSecsSinceEpoch());
        QJsonObject entry = existing.value(path).toObject();
        if (entry.value(QStringLiteral("mtime")).toString() != revision) {
            QJsonArray files;
            QJsonArray subdirs;
            const auto children = QDir(path).entryInfoList(
                QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
            for (const auto &child : children) {
                if (child.isDir() && recursive) subdirs.append(child.fileName());
                if (child.isFile() && extensionMatches(child.fileName(), extensions)) files.append(child.fileName());
            }
            entry = {{QStringLiteral("mtime"), revision}, {QStringLiteral("files"), files},
                     {QStringLiteral("subdirs"), subdirs}};
        }
        updated.insert(path, entry);
        const QDir dir(path);
        auto append = [&](const QString &field, QStringList &destination) {
            const auto names = entry.value(field).toArray();
            for (const auto &value : names) {
                const QString name = value.toString();
                if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..")
                    || name.contains(QLatin1Char('/'))) continue;
                destination.append(dir.filePath(name));
            }
        };
        append(QStringLiteral("files"), found);
        if (recursive) append(QStringLiteral("subdirs"), pending);
    }
    if (existing != updated && cache.mkpath(QStringLiteral("media-index"))) {
        QSaveFile file(indexPath);
        const auto bytes = QJsonDocument(updated).toJson(QJsonDocument::Compact);
        if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()) file.commit();
    }
    found.sort(Qt::CaseInsensitive);
    return found;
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

namespace {

QString normalizedMediaName(QString text)
{
    text = text.toLower();
    text.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral(" "));
    return text.simplified();
}

} // namespace

QString companionVideoForAudio(const QString &audioPath)
{
    const QFileInfo audio(audioPath);
    if (!audio.exists() || audio.fileName().isEmpty()) {
        return {};
    }
    const QString stem = audio.absolutePath() + QLatin1Char('/') + audio.completeBaseName();
    for (const QString &extension : videoExtensions()) {
        const QString candidate = stem + QLatin1Char('.') + extension;
        const QFileInfo info(candidate);
        if (info.exists() && info.isFile() && !info.isSymLink() && info.absoluteFilePath() != audio.absoluteFilePath()) {
            return info.absoluteFilePath();
        }
    }
    return {};
}

QString stripVideoQualifiers(QString name)
{
    name = normalizedMediaName(name);
    const QStringList suffixes = {QStringLiteral("official music video"), QStringLiteral("official video"),
                                  QStringLiteral("music video"), QStringLiteral("lyric video"),
                                  QStringLiteral("lyrics video"), QStringLiteral("official audio"),
                                  QStringLiteral("video"), QStringLiteral("live"), QStringLiteral("hd"),
                                  QStringLiteral("4k")};
    bool changed = true;
    while (changed) {
        changed = false;
        for (const QString &suffix : suffixes) {
            const QString tail = QLatin1Char(' ') + suffix;
            if (name.endsWith(tail)) {
                name.chop(tail.size());
                name = name.simplified();
                changed = true;
            }
        }
    }
    return name;
}

bool namesMatchVideo(const QString &videoName, const QString &wanted)
{
    if (wanted.size() < 2 || videoName.isEmpty()) {
        return false;
    }
    return videoName == wanted || videoName.startsWith(wanted + QLatin1Char(' '))
        || videoName.endsWith(QLatin1Char(' ') + wanted);
}

QString videoMatchingTitle(const QStringList &videos, const QString &artist, const QString &title)
{
    const QString wantedTitle = stripVideoQualifiers(title);
    if (wantedTitle.size() < 2) {
        return {};
    }
    const QString withArtist = stripVideoQualifiers(artist + QLatin1Char(' ') + title);
    for (const QString &path : videos) {
        const QString name = stripVideoQualifiers(QFileInfo(path).completeBaseName());
        if (namesMatchVideo(name, wantedTitle) || (!withArtist.isEmpty() && namesMatchVideo(name, withArtist))) {
            return QFileInfo(path).absoluteFilePath();
        }
    }
    return {};
}

QString thumbnailFileUri(const QString &path)
{
    return QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()).toString(QUrl::FullyEncoded);
}

QString thumbnailMd5(const QString &path)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(thumbnailFileUri(path).toUtf8(), QCryptographicHash::Md5).toHex());
}

QString freedesktopThumbnail(const QString &path)
{
    const QString hash = thumbnailMd5(path);
    QString cache = qEnvironmentVariable("XDG_CACHE_HOME");
    if (cache.isEmpty()) {
        cache = QDir::homePath() + QStringLiteral("/.cache");
    }
    const QString large = cache + QStringLiteral("/thumbnails/large/") + hash + QStringLiteral(".png");
    const QString normal = cache + QStringLiteral("/thumbnails/normal/") + hash + QStringLiteral(".png");
    if (QFileInfo::exists(large)) {
        return large;
    }
    if (QFileInfo::exists(normal)) {
        return normal;
    }
    return {};
}

QString lmpThumbnailPath(const QString &cacheRoot, const QString &path)
{
    const QFileInfo file(path);
    const QString revision = QStringLiteral("-%1-%2").arg(file.lastModified().toMSecsSinceEpoch()).arg(file.size());
    return QDir(cacheRoot).filePath(QStringLiteral("thumbs/") + thumbnailMd5(path) + revision + QStringLiteral(".png"));
}

} // namespace lmp
