// SPDX-License-Identifier: GPL-3.0-or-later

#include "GoogleClient.h"
#include "YouTubeSync.h"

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
        if (row.channel.isEmpty()) {
            row.channel = snippet.value(QStringLiteral("channelTitle")).toString();
        }
        const QJsonObject thumbs = snippet.value(QStringLiteral("thumbnails")).toObject();
        row.thumbnail = thumbs.value(QStringLiteral("high")).toObject().value(QStringLiteral("url")).toString();
        if (row.thumbnail.isEmpty()) {
            row.thumbnail = thumbs.value(QStringLiteral("medium")).toObject().value(QStringLiteral("url")).toString();
        }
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

QList<YtVideoInfo> parseYoutubeVideos(const QByteArray &json)
{
    QList<YtVideoInfo> list;
    for (const QJsonValue &value : objectOf(json).value(QStringLiteral("items")).toArray()) {
        const QJsonObject item = value.toObject();
        YtVideoInfo row;
        row.videoId = item.value(QStringLiteral("id")).toString();
        const QJsonObject snippet = item.value(QStringLiteral("snippet")).toObject();
        row.title = snippet.value(QStringLiteral("title")).toString();
        row.channel = snippet.value(QStringLiteral("channelTitle")).toString();
        row.durationMs = parseIso8601DurationMs(
            item.value(QStringLiteral("contentDetails")).toObject().value(QStringLiteral("duration")).toString());
        if (!row.videoId.isEmpty()) {
            list.append(row);
        }
    }
    return list;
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

QString parseGoogleAccountEmail(const QByteArray &json)
{
    return objectOf(json).value(QStringLiteral("email")).toString().trimmed();
}

QString GoogleClient::accountEmail()
{
    const HttpReply reply = call(QStringLiteral("GET"), QUrl(QStringLiteral("https://www.googleapis.com/oauth2/v3/userinfo")),
                                 {}, {}, {}, 0);
    if (!status_.error.isEmpty()) {
        return {};
    }
    return parseGoogleAccountEmail(reply.body);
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

QList<YtVideoInfo> GoogleClient::youtubeVideoDetails(const QStringList &ids)
{
    QList<YtVideoInfo> all;
    for (int offset = 0; offset < ids.size(); offset += 50) {
        QStringList slice;
        for (int index = offset; index < ids.size() && index < offset + 50; ++index) {
            if (!ids.at(index).isEmpty()) {
                slice.append(ids.at(index));
            }
        }
        if (slice.isEmpty()) {
            continue;
        }
        QUrl url(QStringLiteral("https://www.googleapis.com/youtube/v3/videos"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("part"), QStringLiteral("contentDetails,snippet"));
        query.addQueryItem(QStringLiteral("id"), slice.join(QLatin1Char(',')));
        url.setQuery(query);
        const HttpReply reply = call(QStringLiteral("GET"), url, {}, {}, {}, YoutubeQuota::kListCost);
        if (!status_.error.isEmpty()) {
            return all;
        }
        all += parseYoutubeVideos(reply.body);
    }
    return all;
}

} // namespace lmp
