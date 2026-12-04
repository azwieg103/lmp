// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PhotosPicker.h"
#include "YouTubeSync.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QUrl>

namespace lmp {

struct HttpReply {
    int status = 0;
    QByteArray body;
    QString error;
    QList<QPair<QByteArray, QByteArray>> headers;
};

class HttpTransport {
public:
    virtual ~HttpTransport() = default;
    virtual HttpReply send(const QString &method, const QUrl &url, const QByteArray &body, const QByteArray &contentType,
                           const QByteArray &bearer, const QList<QPair<QByteArray, QByteArray>> &extra) = 0;
};

struct ApiStatus {
    QString error;
    bool quotaReached = false;
    bool unauthorized = false;
    bool rateLimited = false;
    int status = 0;
};

struct YtPlaylistInfo {
    QString id;
    QString title;
    QString privacy;
    int itemCount = 0;
};

struct YtPlaylistItem {
    QString playlistItemId;
    QString videoId;
    QString title;
    QString channel;
    QString etag;
    int position = 0;
};

struct YtVideoInfo {
    QString videoId;
    QString title;
    QString channel;
    qint64 durationMs = 0;
};

ApiStatus parseGoogleStatus(int httpStatus, const QByteArray &body);
QList<YtPlaylistInfo> parseYoutubePlaylists(const QByteArray &json, QString *pageToken);
QList<YtPlaylistItem> parseYoutubePlaylistItems(const QByteArray &json, QString *pageToken);
QList<YoutubeCandidate> parseYoutubeSearch(const QByteArray &json);
QList<YtVideoInfo> parseYoutubeVideos(const QByteArray &json);
QByteArray youtubeInsertBody(const QString &playlistId, const QString &videoId);
QByteArray youtubeCreatePlaylistBody(const QString &title);
QString parseGoogleAccountEmail(const QByteArray &json);

class GoogleClient {
public:
    explicit GoogleClient(HttpTransport *transport);
    void setAccessToken(const QByteArray &token);
    ApiStatus lastStatus() const { return status_; }

    YoutubeToken exchangeCode(const QString &code, const QString &clientId, const QString &clientSecret,
                              const QString &redirectUri, const QByteArray &verifier);
    YoutubeToken refresh(const QString &clientId, const QString &clientSecret, const QString &refreshToken);

    QString channelTitle();
    QString accountEmail();
    QList<YtPlaylistInfo> youtubePlaylists();
    QList<YtPlaylistItem> youtubeItems(const QString &playlistId);
    QList<YoutubeCandidate> youtubeSearch(const QString &query, qint64 wantedMs);
    QString createYoutubePlaylist(const QString &title);
    QString insertYoutubeItem(const QString &playlistId, const QString &videoId);
    bool deleteYoutubeItem(const QString &playlistItemId);

    PickerSession startPicker();
    PickerSession pollPicker(const QString &sessionId);
    QList<PickedMedia> pickerItems(const QString &sessionId);
    // Returns the response body. The caller keeps it in memory.
    QByteArray fetchAuthorized(const QUrl &url);

    int unitsSpent() const { return units_; }

private:
    HttpReply call(const QString &method, const QUrl &url, const QByteArray &body, const QByteArray &contentType,
                   const QList<QPair<QByteArray, QByteArray>> &extra, int units);
    bool ok(const HttpReply &reply, int units);

    HttpTransport *transport_ = nullptr;
    QByteArray token_;
    ApiStatus status_;
    int units_ = 0;
};

} // namespace lmp
