// SPDX-License-Identifier: GPL-3.0-or-later

#include "GoogleClient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

namespace lmp {
namespace {

QJsonObject objectOf(const QByteArray &json)
{
    return QJsonDocument::fromJson(json).object();
}

QString reasonOf(const QJsonObject &root)
{
    const QJsonArray errors = root.value(QStringLiteral("error")).toObject().value(QStringLiteral("errors")).toArray();
    if (!errors.isEmpty()) {
        return errors.first().toObject().value(QStringLiteral("reason")).toString();
    }
    return root.value(QStringLiteral("error")).toObject().value(QStringLiteral("status")).toString();
}

} // namespace

ApiStatus parseGoogleStatus(int httpStatus, const QByteArray &body)
{
    ApiStatus status;
    status.status = httpStatus;
    if (httpStatus >= 200 && httpStatus < 300) {
        return status;
    }
    const QString reason = reasonOf(objectOf(body));
    const QString message = objectOf(body).value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
    status.quotaReached = reason == QLatin1String("quotaExceeded") || reason == QLatin1String("dailyLimitExceeded");
    status.rateLimited = httpStatus == 429 || reason == QLatin1String("rateLimitExceeded");
    status.unauthorized = httpStatus == 401 || reason == QLatin1String("authError") || reason == QLatin1String("invalid_grant");
    if (httpStatus == 0) {
        status.error = QStringLiteral("Google is offline. Nothing was changed.");
        return status;
    }
    if (status.quotaReached) {
        status.error = QStringLiteral("YouTube quota reached, resume tomorrow.");
    } else if (status.rateLimited) {
        status.error = QStringLiteral("Google is rate limiting requests. Try again in a few minutes.");
    } else if (status.unauthorized) {
        status.error = QStringLiteral("Google sign-in expired. Sign in again.");
    } else if (httpStatus == 0) {
        status.error = QStringLiteral("Google is offline. Nothing was changed.");
    } else {
        status.error = message.isEmpty() ? QStringLiteral("Google returned HTTP %1.").arg(httpStatus) : message;
    }
    return status;
}

QList<YtPlaylistInfo> parseYoutubePlaylists(const QByteArray &json, QString *pageToken)
{
    QList<YtPlaylistInfo> list;
    const QJsonObject root = objectOf(json);
    if (pageToken) {
        *pageToken = root.value(QStringLiteral("nextPageToken")).toString();
    }
    for (const QJsonValue &value : root.value(QStringLiteral("items")).toArray()) {
        const QJsonObject item = value.toObject();
        YtPlaylistInfo info;
        info.id = item.value(QStringLiteral("id")).toString();
        info.title = item.value(QStringLiteral("snippet")).toObject().value(QStringLiteral("title")).toString();
        info.privacy = item.value(QStringLiteral("status")).toObject().value(QStringLiteral("privacyStatus")).toString();
        info.itemCount = item.value(QStringLiteral("contentDetails")).toObject().value(QStringLiteral("itemCount")).toInt();
        if (!info.id.isEmpty()) {
            list.append(info);
        }
    }
    return list;
}

QList<YtPlaylistItem> parseYoutubePlaylistItems(const QByteArray &json, QString *pageToken)
{
    QList<YtPlaylistItem> list;
    const QJsonObject root = objectOf(json);
    if (pageToken) {
        *pageToken = root.value(QStringLiteral("nextPageToken")).toString();
    }
    for (const QJsonValue &value : root.value(QStringLiteral("items")).toArray()) {
        const QJsonObject item = value.toObject();
        YtPlaylistItem row;
        row.playlistItemId = item.value(QStringLiteral("id")).toString();
        row.etag = item.value(QStringLiteral("etag")).toString();
        const QJsonObject snippet = item.value(QStringLiteral("snippet")).toObject();
        row.title = snippet.value(QStringLiteral("title")).toString();
        row.channel = snippet.value(QStringLiteral("videoOwnerChannelTitle")).toString();
        row.position = snippet.value(QStringLiteral("position")).toInt();
        row.videoId = snippet.value(QStringLiteral("resourceId")).toObject().value(QStringLiteral("videoId")).toString();
        if (row.videoId.isEmpty()) {
            row.videoId = item.value(QStringLiteral("contentDetails")).toObject().value(QStringLiteral("videoId")).toString();
        }
        if (!row.videoId.isEmpty()) {
            list.append(row);
        }
    }
    return list;
}

QList<YoutubeCandidate> parseYoutubeSearch(const QByteArray &json)
{
    QList<YoutubeCandidate> list;
    for (const QJsonValue &value : objectOf(json).value(QStringLiteral("items")).toArray()) {
        const QJsonObject item = value.toObject();
        YoutubeCandidate hit;
        hit.videoId = item.value(QStringLiteral("id")).toObject().value(QStringLiteral("videoId")).toString();
        hit.title = item.value(QStringLiteral("snippet")).toObject().value(QStringLiteral("title")).toString();
        hit.channel = item.value(QStringLiteral("snippet")).toObject().value(QStringLiteral("channelTitle")).toString();
        if (!hit.videoId.isEmpty()) {
            list.append(hit);
        }
    }
    return list;
}

QList<YtVideoInfo> parseYoutubeVideos(const QByteArray &json)
{
    QList<YtVideoInfo> list;
    for (const QJsonValue &value : objectOf(json).value(QStringLiteral("items")).toArray()) {
        const QJsonObject item = value.toObject();
        YtVideoInfo info;
        info.videoId = item.value(QStringLiteral("id")).toString();
        info.title = item.value(QStringLiteral("snippet")).toObject().value(QStringLiteral("title")).toString();
        info.channel = item.value(QStringLiteral("snippet")).toObject().value(QStringLiteral("channelTitle")).toString();
        info.durationMs = parseIso8601DurationMs(
            item.value(QStringLiteral("contentDetails")).toObject().value(QStringLiteral("duration")).toString());
        if (!info.videoId.isEmpty()) {
            list.append(info);
        }
    }
    return list;
}

QList<PhotoAlbumInfo> parsePhotoAlbums(const QByteArray &json)
{
    QList<PhotoAlbumInfo> list;
    for (const QJsonValue &value : objectOf(json).value(QStringLiteral("albums")).toArray()) {
        const QJsonObject album = value.toObject();
        PhotoAlbumInfo info;
        info.id = album.value(QStringLiteral("id")).toString();
        info.title = album.value(QStringLiteral("title")).toString();
        if (!info.id.isEmpty()) {
            list.append(info);
        }
    }
    return list;
}

QList<PhotoMediaInfo> parsePhotoMedia(const QByteArray &json, QString *pageToken)
{
    QList<PhotoMediaInfo> list;
    const QJsonObject root = objectOf(json);
    if (pageToken) {
        *pageToken = root.value(QStringLiteral("nextPageToken")).toString();
    }
    for (const QJsonValue &value : root.value(QStringLiteral("mediaItems")).toArray()) {
        const QJsonObject item = value.toObject();
        PhotoMediaInfo info;
        info.id = item.value(QStringLiteral("id")).toString();
        info.baseUrl = item.value(QStringLiteral("baseUrl")).toString();
        info.fileName = item.value(QStringLiteral("filename")).toString();
        info.mimeType = item.value(QStringLiteral("mimeType")).toString();
        if (!info.id.isEmpty()) {
            list.append(info);
        }
    }
    return list;
}

PickerSession parsePickerSession(const QByteArray &json)
{
    PickerSession session;
    const QJsonObject root = objectOf(json);
    session.id = root.value(QStringLiteral("id")).toString();
    session.pickerUri = root.value(QStringLiteral("pickerUri")).toString();
    session.mediaItemsSet = root.value(QStringLiteral("mediaItemsSet")).toBool();
    if (session.id.isEmpty()) {
        session.error = root.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
    }
    return session;
}

QList<PhotoMediaInfo> parsePickerMedia(const QByteArray &json)
{
    return parsePhotoMedia(json, nullptr);
}

QByteArray youtubeInsertBody(const QString &playlistId, const QString &videoId)
{
    QJsonObject resource;
    resource.insert(QStringLiteral("kind"), QStringLiteral("youtube#video"));
    resource.insert(QStringLiteral("videoId"), videoId);
    QJsonObject snippet;
    snippet.insert(QStringLiteral("playlistId"), playlistId);
    snippet.insert(QStringLiteral("resourceId"), resource);
    QJsonObject root;
    root.insert(QStringLiteral("snippet"), snippet);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QByteArray youtubeCreatePlaylistBody(const QString &title)
{
    QJsonObject snippet;
    snippet.insert(QStringLiteral("title"), title);
    snippet.insert(QStringLiteral("description"), QStringLiteral("Linux Media Player"));
    QJsonObject status;
    status.insert(QStringLiteral("privacyStatus"), QStringLiteral("private"));
    QJsonObject root;
    root.insert(QStringLiteral("snippet"), snippet);
    root.insert(QStringLiteral("status"), status);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QByteArray photoBatchCreateBody(const QString &albumId, const QString &uploadToken, const QString &fileName)
{
    QJsonObject simple;
    simple.insert(QStringLiteral("uploadToken"), uploadToken);
    simple.insert(QStringLiteral("fileName"), fileName);
    QJsonObject item;
    item.insert(QStringLiteral("simpleMediaItem"), simple);
    QJsonObject root;
    root.insert(QStringLiteral("albumId"), albumId);
    root.insert(QStringLiteral("newMediaItems"), QJsonArray{item});
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QByteArray photoRemoveBody(const QStringList &mediaItemIds)
{
    QJsonArray ids;
    for (const QString &id : mediaItemIds) {
        ids.append(id);
    }
    QJsonObject root;
    root.insert(QStringLiteral("mediaItemIds"), ids);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

GoogleClient::GoogleClient(HttpTransport *transport)
    : transport_(transport)
{
}

void GoogleClient::setAccessToken(const QByteArray &token)
{
    token_ = token;
}

HttpReply GoogleClient::call(const QString &method, const QUrl &url, const QByteArray &body, const QByteArray &contentType,
                             const QList<QPair<QByteArray, QByteArray>> &extra, int units)
{
    status_ = {};
    if (!transport_) {
        status_.error = QStringLiteral("Google is offline. Nothing was changed.");
        return {};
    }
    const HttpReply reply = transport_->send(method, url, body, contentType, token_, extra);
    ok(reply, units);
    return reply;
}

bool GoogleClient::ok(const HttpReply &reply, int units)
{
    status_ = parseGoogleStatus(reply.status, reply.body);
    if (!status_.error.isEmpty()) {
        if (reply.status == 0 && status_.error.isEmpty()) {
            status_.error = reply.error;
        }
        return false;
    }
    if (reply.status == 0) {
        status_.error = reply.error.isEmpty() ? QStringLiteral("Google is offline. Nothing was changed.") : reply.error;
        return false;
    }
    units_ += units;
    return true;
}

YoutubeToken GoogleClient::exchangeCode(const QString &code, const QString &clientId, const QString &clientSecret,
                                        const QString &redirectUri, const QByteArray &verifier)
{
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("code"), code);
    form.addQueryItem(QStringLiteral("client_id"), clientId);
    form.addQueryItem(QStringLiteral("client_secret"), clientSecret);
    form.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    form.addQueryItem(QStringLiteral("code_verifier"), QString::fromLatin1(verifier));
    const HttpReply reply = call(QStringLiteral("POST"), QUrl(QStringLiteral("https://oauth2.googleapis.com/token")),
                                 form.query(QUrl::FullyEncoded).toUtf8(),
                                 QByteArray("application/x-www-form-urlencoded"), {}, 0);
    YoutubeToken token = parseYoutubeToken(reply.body);
    if (!status_.error.isEmpty() && token.error.isEmpty()) {
        token.error = status_.error;
        token.revoked = status_.unauthorized;
    }
    if (!token.accessToken.isEmpty()) {
        token_ = token.accessToken.toUtf8();
        status_ = {};
    }
    return token;
}

YoutubeToken GoogleClient::refresh(const QString &clientId, const QString &clientSecret, const QString &refreshToken)
{
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("client_id"), clientId);
    form.addQueryItem(QStringLiteral("client_secret"), clientSecret);
    form.addQueryItem(QStringLiteral("refresh_token"), refreshToken);
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    const HttpReply reply = call(QStringLiteral("POST"), QUrl(QStringLiteral("https://oauth2.googleapis.com/token")),
                                 form.query(QUrl::FullyEncoded).toUtf8(),
                                 QByteArray("application/x-www-form-urlencoded"), {}, 0);
    YoutubeToken token = parseYoutubeToken(reply.body);
    if (token.refreshToken.isEmpty()) {
        token.refreshToken = refreshToken;
    }
    if (!status_.error.isEmpty() && token.error.isEmpty()) {
        token.error = status_.error;
        token.revoked = status_.unauthorized;
    }
    if (!token.accessToken.isEmpty()) {
        token_ = token.accessToken.toUtf8();
        status_ = {};
    }
    return token;
}

QString GoogleClient::channelTitle()
{
    QUrl url(QStringLiteral("https://www.googleapis.com/youtube/v3/channels"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("part"), QStringLiteral("snippet"));
    query.addQueryItem(QStringLiteral("mine"), QStringLiteral("true"));
    url.setQuery(query);
    const HttpReply reply = call(QStringLiteral("GET"), url, {}, {}, {}, YoutubeQuota::kListCost);
    if (!status_.error.isEmpty()) {
        return {};
    }
    const QJsonArray items = objectOf(reply.body).value(QStringLiteral("items")).toArray();
    if (items.isEmpty()) {
        return {};
    }
    return items.first().toObject().value(QStringLiteral("snippet")).toObject().value(QStringLiteral("title")).toString();
}

QList<YtPlaylistInfo> GoogleClient::youtubePlaylists()
{
    QList<YtPlaylistInfo> all;
    QString page;
    do {
        QUrl url(QStringLiteral("https://www.googleapis.com/youtube/v3/playlists"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("part"), QStringLiteral("snippet,contentDetails,status"));
        query.addQueryItem(QStringLiteral("mine"), QStringLiteral("true"));
        query.addQueryItem(QStringLiteral("maxResults"), QStringLiteral("50"));
        if (!page.isEmpty()) {
            query.addQueryItem(QStringLiteral("pageToken"), page);
        }
        url.setQuery(query);
        const HttpReply reply = call(QStringLiteral("GET"), url, {}, {}, {}, YoutubeQuota::kListCost);
        if (!status_.error.isEmpty()) {
            return all;
        }
        all += parseYoutubePlaylists(reply.body, &page);
    } while (!page.isEmpty());
    return all;
}

QList<YtPlaylistItem> GoogleClient::youtubeItems(const QString &playlistId)
{
    QList<YtPlaylistItem> all;
    QString page;
    do {
        QUrl url(QStringLiteral("https://www.googleapis.com/youtube/v3/playlistItems"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("part"), QStringLiteral("snippet,contentDetails"));
        query.addQueryItem(QStringLiteral("playlistId"), playlistId);
        query.addQueryItem(QStringLiteral("maxResults"), QStringLiteral("50"));
        if (!page.isEmpty()) {
            query.addQueryItem(QStringLiteral("pageToken"), page);
        }
        url.setQuery(query);
        const HttpReply reply = call(QStringLiteral("GET"), url, {}, {}, {}, YoutubeQuota::kListCost);
        if (!status_.error.isEmpty()) {
            return all;
        }
        all += parseYoutubePlaylistItems(reply.body, &page);
    } while (!page.isEmpty());
    return all;
}

QList<YoutubeCandidate> GoogleClient::youtubeSearch(const QString &queryText, qint64 wantedMs)
{
    QUrl url(QStringLiteral("https://www.googleapis.com/youtube/v3/search"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("part"), QStringLiteral("snippet"));
    query.addQueryItem(QStringLiteral("type"), QStringLiteral("video"));
    query.addQueryItem(QStringLiteral("maxResults"), QStringLiteral("5"));
    query.addQueryItem(QStringLiteral("q"), queryText);
    url.setQuery(query);
    const HttpReply reply = call(QStringLiteral("GET"), url, {}, {}, {}, YoutubeQuota::kSearchCost);
    if (!status_.error.isEmpty()) {
        return {};
    }
    QList<YoutubeCandidate> hits = parseYoutubeSearch(reply.body);
    if (hits.isEmpty()) {
        return {};
    }
    QStringList ids;
    for (const YoutubeCandidate &hit : hits) {
        ids.append(hit.videoId);
    }
    QUrl videos(QStringLiteral("https://www.googleapis.com/youtube/v3/videos"));
    QUrlQuery videoQuery;
    videoQuery.addQueryItem(QStringLiteral("part"), QStringLiteral("contentDetails,snippet"));
    videoQuery.addQueryItem(QStringLiteral("id"), ids.join(QLatin1Char(',')));
    videos.setQuery(videoQuery);
    const HttpReply detail = call(QStringLiteral("GET"), videos, {}, {}, {}, YoutubeQuota::kListCost);
    if (status_.error.isEmpty()) {
        const QList<YtVideoInfo> infos = parseYoutubeVideos(detail.body);
        for (YoutubeCandidate &hit : hits) {
            for (const YtVideoInfo &info : infos) {
                if (info.videoId == hit.videoId) {
                    hit.durationMs = info.durationMs;
                    if (!info.channel.isEmpty()) {
                        hit.channel = info.channel;
                    }
                }
            }
        }
    }
    const YoutubeCandidate best = pickYoutubeCandidate(hits, wantedMs);
    QList<YoutubeCandidate> scored;
    for (YoutubeCandidate hit : hits) {
        hit.confidence = youtubeMatchConfidence(hit.channel, wantedMs, hit.durationMs);
        hit.needsReview = hit.confidence < 75 || !durationWithinFifteenSeconds(wantedMs, hit.durationMs);
        scored.append(hit);
    }
    Q_UNUSED(best);
    return scored;
}

QString GoogleClient::createYoutubePlaylist(const QString &title)
{
    QUrl url(QStringLiteral("https://www.googleapis.com/youtube/v3/playlists"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("part"), QStringLiteral("snippet,status"));
    url.setQuery(query);
    const HttpReply reply = call(QStringLiteral("POST"), url, youtubeCreatePlaylistBody(title),
                                 QByteArray("application/json"), {}, YoutubeQuota::kWriteCost);
    if (!status_.error.isEmpty()) {
        return {};
    }
    return objectOf(reply.body).value(QStringLiteral("id")).toString();
}

QString GoogleClient::insertYoutubeItem(const QString &playlistId, const QString &videoId)
{
    QUrl url(QStringLiteral("https://www.googleapis.com/youtube/v3/playlistItems"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("part"), QStringLiteral("snippet"));
    url.setQuery(query);
    const HttpReply reply = call(QStringLiteral("POST"), url, youtubeInsertBody(playlistId, videoId),
                                 QByteArray("application/json"), {}, YoutubeQuota::kWriteCost);
    if (!status_.error.isEmpty()) {
        return {};
    }
    return objectOf(reply.body).value(QStringLiteral("id")).toString();
}

bool GoogleClient::deleteYoutubeItem(const QString &playlistItemId)
{
    QUrl url(QStringLiteral("https://www.googleapis.com/youtube/v3/playlistItems"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("id"), playlistItemId);
    url.setQuery(query);
    call(QStringLiteral("DELETE"), url, {}, {}, {}, YoutubeQuota::kWriteCost);
    return status_.error.isEmpty();
}

QString GoogleClient::createPhotoAlbum(const QString &title)
{
    QJsonObject album;
    album.insert(QStringLiteral("title"), title);
    QJsonObject root;
    root.insert(QStringLiteral("album"), album);
    const HttpReply reply = call(QStringLiteral("POST"), QUrl(QStringLiteral("https://photoslibrary.googleapis.com/v1/albums")),
                                 QJsonDocument(root).toJson(QJsonDocument::Compact), QByteArray("application/json"), {}, 1);
    if (!status_.error.isEmpty()) {
        return {};
    }
    return objectOf(reply.body).value(QStringLiteral("id")).toString();
}

QList<PhotoAlbumInfo> GoogleClient::photoAlbums()
{
    const HttpReply reply = call(QStringLiteral("GET"), QUrl(QStringLiteral("https://photoslibrary.googleapis.com/v1/albums")),
                                 {}, {}, {}, 1);
    if (!status_.error.isEmpty()) {
        return {};
    }
    return parsePhotoAlbums(reply.body);
}

QList<PhotoMediaInfo> GoogleClient::photoAlbumItems(const QString &albumId)
{
    QList<PhotoMediaInfo> all;
    QString page;
    do {
        QJsonObject body;
        body.insert(QStringLiteral("albumId"), albumId);
        body.insert(QStringLiteral("pageSize"), 100);
        if (!page.isEmpty()) {
            body.insert(QStringLiteral("pageToken"), page);
        }
        const HttpReply reply = call(QStringLiteral("POST"),
                                     QUrl(QStringLiteral("https://photoslibrary.googleapis.com/v1/mediaItems:search")),
                                     QJsonDocument(body).toJson(QJsonDocument::Compact), QByteArray("application/json"), {}, 1);
        if (!status_.error.isEmpty()) {
            return all;
        }
        all += parsePhotoMedia(reply.body, &page);
    } while (!page.isEmpty());
    return all;
}

QString GoogleClient::uploadPhoto(const QByteArray &bytes, const QString &mimeType, const QString &fileName)
{
    Q_UNUSED(fileName);
    const QList<QPair<QByteArray, QByteArray>> startHeaders = {
        {QByteArray("X-Goog-Upload-Command"), QByteArray("start")},
        {QByteArray("X-Goog-Upload-Protocol"), QByteArray("resumable")},
        {QByteArray("X-Goog-Upload-Content-Type"), mimeType.toUtf8()},
        {QByteArray("X-Goog-Upload-Raw-Size"), QByteArray::number(bytes.size())},
    };
    const HttpReply started = call(QStringLiteral("POST"), QUrl(QStringLiteral("https://photoslibrary.googleapis.com/v1/uploads")),
                                   {}, mimeType.toUtf8(), startHeaders, 1);
    if (!status_.error.isEmpty()) {
        return {};
    }
    QByteArray uploadUrl;
    for (const auto &header : started.headers) {
        if (header.first.toLower() == "x-goog-upload-url") {
            uploadUrl = header.second;
        }
    }
    if (uploadUrl.isEmpty()) {
        status_.error = QStringLiteral("Google Photos did not start the upload.");
        return {};
    }
    const QList<QPair<QByteArray, QByteArray>> finishHeaders = {
        {QByteArray("X-Goog-Upload-Command"), QByteArray("upload, finalize")},
        {QByteArray("X-Goog-Upload-Offset"), QByteArray("0")},
    };
    const HttpReply finished = call(QStringLiteral("POST"), QUrl(QString::fromUtf8(uploadUrl)), bytes, mimeType.toUtf8(),
                                    finishHeaders, 0);
    if (!status_.error.isEmpty()) {
        return {};
    }
    return QString::fromUtf8(finished.body).trimmed();
}

QString GoogleClient::createPhotoItem(const QString &albumId, const QString &uploadToken, const QString &fileName)
{
    const HttpReply reply = call(QStringLiteral("POST"),
                                 QUrl(QStringLiteral("https://photoslibrary.googleapis.com/v1/mediaItems:batchCreate")),
                                 photoBatchCreateBody(albumId, uploadToken, fileName), QByteArray("application/json"), {}, 1);
    if (!status_.error.isEmpty()) {
        return {};
    }
    const QJsonArray results = objectOf(reply.body).value(QStringLiteral("newMediaItemResults")).toArray();
    if (results.isEmpty()) {
        status_.error = QStringLiteral("Google Photos did not create the item.");
        return {};
    }
    return results.first().toObject().value(QStringLiteral("mediaItem")).toObject().value(QStringLiteral("id")).toString();
}

bool GoogleClient::removeFromPhotoAlbum(const QString &albumId, const QStringList &mediaItemIds)
{
    if (mediaItemIds.isEmpty()) {
        return true;
    }
    const QUrl url(QStringLiteral("https://photoslibrary.googleapis.com/v1/albums/%1:batchRemoveMediaItems").arg(albumId));
    call(QStringLiteral("POST"), url, photoRemoveBody(mediaItemIds), QByteArray("application/json"), {}, 1);
    return status_.error.isEmpty();
}

PickerSession GoogleClient::startPicker()
{
    const HttpReply reply = call(QStringLiteral("POST"), QUrl(QStringLiteral("https://photospicker.googleapis.com/v1/sessions")),
                                 QByteArray("{}"), QByteArray("application/json"), {}, 1);
    PickerSession session = parsePickerSession(reply.body);
    if (!status_.error.isEmpty()) {
        session.error = status_.error;
    }
    return session;
}

PickerSession GoogleClient::pollPicker(const QString &sessionId)
{
    const HttpReply reply = call(QStringLiteral("GET"),
                                 QUrl(QStringLiteral("https://photospicker.googleapis.com/v1/sessions/%1").arg(sessionId)), {}, {},
                                 {}, 1);
    PickerSession session = parsePickerSession(reply.body);
    if (!status_.error.isEmpty()) {
        session.error = status_.error;
    }
    return session;
}

QList<PhotoMediaInfo> GoogleClient::pickerItems(const QString &sessionId)
{
    QUrl url(QStringLiteral("https://photospicker.googleapis.com/v1/mediaItems"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("sessionId"), sessionId);
    url.setQuery(query);
    const HttpReply reply = call(QStringLiteral("GET"), url, {}, {}, {}, 1);
    if (!status_.error.isEmpty()) {
        return {};
    }
    return parsePickerMedia(reply.body);
}

} // namespace lmp
