// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QCache>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace lmp {

// Stream-only Google Photos Picker. These helpers build URLs and keep bytes
// in a memory cache. They do not write files, upload, or sync a library.

struct PickerSession {
    QString id;
    QString pickerUri;
    bool mediaItemsSet = false;
    QString error;
    int pollIntervalMs = 2000;
    int timeoutMs = 600000;
};

struct PickedMedia {
    QString id;
    QString fileName;
    QString mimeType;
    QString baseUrl;
    int width = 0;
    int height = 0;
    bool video = false;
};

QString photosPickerScope();
// YouTube and the Photos Picker are separate switches. The Picker scope is
// included only when Google Photos is turned on, so a later sign-in can add it.
QStringList googleAccountScopes(bool youtube, bool photos);

QString pickerThumbnailUrl(const QString &baseUrl);
QString pickerPhotoUrl(const QString &baseUrl, int width, int height);
QString pickerVideoUrl(const QString &baseUrl);

int pickerUrlLifetimeSeconds();
QString pickerExpiredMessage();
bool pickerSessionExpired(const QDateTime &fetchedAt, const QDateTime &now);
bool pickerBytesExpired(int httpStatus);

PickerSession parsePickerSession(const QByteArray &json);
QList<PickedMedia> parsePickerMedia(const QByteArray &json, QString *pageToken);

// Encoded image bytes only. Cost is the byte size, and a full item that does
// not fit is not stored. There is no directory and no file path.
class PhotoByteCache {
public:
    explicit PhotoByteCache(int maxBytes = 64 * 1024 * 1024);
    PhotoByteCache(const PhotoByteCache &) = delete;
    PhotoByteCache &operator=(const PhotoByteCache &) = delete;

    void clear();
    void insert(const QString &key, const QByteArray &bytes);
    bool contains(const QString &key) const;
    QByteArray value(const QString &key) const;
    int maxBytes() const { return maxBytes_; }
    int totalCost() const { return cache_.totalCost(); }

private:
    int maxBytes_ = 0;
    QCache<QString, QByteArray> cache_;
};

} // namespace lmp
