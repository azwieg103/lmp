// SPDX-License-Identifier: GPL-3.0-or-later

#include "PhotosPicker.h"

#include "YouTubeSync.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace lmp {
namespace {

QString sizedUrl(const QString &baseUrl, const QString &suffix)
{
    const QString base = baseUrl.trimmed();
    if (base.isEmpty()) {
        return {};
    }
    return base + suffix;
}

int durationMs(const QString &text, int fallback)
{
    const QString value = text.trimmed();
    bool ok = false;
    if (value.endsWith(QLatin1String("ms"))) {
        const int ms = qRound(value.left(value.size() - 2).toDouble(&ok));
        return ok && ms > 0 ? ms : fallback;
    }
    if (value.endsWith(QLatin1Char('s'))) {
        const int ms = qRound(value.left(value.size() - 1).toDouble(&ok) * 1000.0);
        return ok && ms > 0 ? ms : fallback;
    }
    return fallback;
}

} // namespace

QString photosPickerScope()
{
    return QStringLiteral("https://www.googleapis.com/auth/photospicker.mediaitems.readonly");
}

QStringList googleAccountScopes(bool youtube, bool photos)
{
    QStringList scopes;
    if (youtube) {
        scopes.append(youtubeScope());
    }
    if (photos) {
        scopes.append(photosPickerScope());
    }
    if (!scopes.isEmpty()) {
        scopes.prepend(QStringLiteral("openid"));
        scopes.prepend(QStringLiteral("email"));
    }
    return scopes;
}

QString pickerThumbnailUrl(const QString &baseUrl)
{
    return sizedUrl(baseUrl, QStringLiteral("=w256-h256"));
}

QString pickerPhotoUrl(const QString &baseUrl, int width, int height)
{
    const int wide = width > 0 ? width : 2048;
    const int high = height > 0 ? height : 2048;
    return sizedUrl(baseUrl, QStringLiteral("=w%1-h%2").arg(wide).arg(high));
}

QString pickerVideoUrl(const QString &baseUrl)
{
    return sizedUrl(baseUrl, QStringLiteral("=dv"));
}

int pickerUrlLifetimeSeconds()
{
    return 60 * 60;
}

QString pickerExpiredMessage()
{
    return QStringLiteral("Google session expired - choose again");
}

bool pickerSessionExpired(const QDateTime &fetchedAt, const QDateTime &now)
{
    if (!fetchedAt.isValid() || !now.isValid()) {
        return true;
    }
    return fetchedAt.secsTo(now) >= pickerUrlLifetimeSeconds();
}

bool pickerBytesExpired(int httpStatus)
{
    return httpStatus == 403 || httpStatus == 410;
}

PickerSession parsePickerSession(const QByteArray &json)
{
    PickerSession session;
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    session.id = root.value(QStringLiteral("id")).toString();
    session.pickerUri = root.value(QStringLiteral("pickerUri")).toString();
    session.mediaItemsSet = root.value(QStringLiteral("mediaItemsSet")).toBool();
    const QJsonObject polling = root.value(QStringLiteral("pollingConfig")).toObject();
    session.pollIntervalMs = qBound(1000, durationMs(polling.value(QStringLiteral("pollInterval")).toString(), 2000), 10000);
    session.timeoutMs = qBound(30000, durationMs(polling.value(QStringLiteral("timeoutIn")).toString(), 600000), 30 * 60 * 1000);
    if (session.id.isEmpty()) {
        session.error = root.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
    }
    return session;
}

QList<PickedMedia> parsePickerMedia(const QByteArray &json, QString *pageToken)
{
    QList<PickedMedia> list;
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (pageToken) {
        *pageToken = root.value(QStringLiteral("nextPageToken")).toString();
    }
    for (const QJsonValue &value : root.value(QStringLiteral("mediaItems")).toArray()) {
        const QJsonObject item = value.toObject();
        const QJsonObject file = item.value(QStringLiteral("mediaFile")).toObject();
        const QJsonObject meta = file.value(QStringLiteral("mediaFileMetadata")).toObject();
        PickedMedia media;
        media.id = item.value(QStringLiteral("id")).toString();
        media.fileName = file.value(QStringLiteral("filename")).toString();
        media.mimeType = file.value(QStringLiteral("mimeType")).toString();
        media.baseUrl = file.value(QStringLiteral("baseUrl")).toString();
        media.width = meta.value(QStringLiteral("width")).toInt();
        media.height = meta.value(QStringLiteral("height")).toInt();
        const QString type = item.value(QStringLiteral("type")).toString();
        media.video = type == QLatin1String("VIDEO") || media.mimeType.startsWith(QLatin1String("video/"));
        if (!media.id.isEmpty() && !media.baseUrl.isEmpty()) {
            list.append(media);
        }
    }
    return list;
}

PhotoByteCache::PhotoByteCache(int maxBytes)
    : maxBytes_(qMax(1, maxBytes))
{
    cache_.setMaxCost(maxBytes_);
}

void PhotoByteCache::clear()
{
    cache_.clear();
}

void PhotoByteCache::insert(const QString &key, const QByteArray &bytes)
{
    if (key.isEmpty() || bytes.isEmpty() || bytes.size() > maxBytes_) {
        return;
    }
    cache_.insert(key, new QByteArray(bytes), bytes.size());
}

bool PhotoByteCache::contains(const QString &key) const
{
    return cache_.contains(key);
}

QByteArray PhotoByteCache::value(const QString &key) const
{
    const QByteArray *found = cache_.object(key);
    return found ? *found : QByteArray();
}

} // namespace lmp
