// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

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

struct PhotoAlbumInfo {
    QString id;
    QString title;
};

struct PhotoMediaInfo {
    QString id;
    QString fileName;
    QString baseUrl;
    QString mimeType;
};

struct PickerSession {
    QString id;
    QString pickerUri;
    bool mediaItemsSet = false;
    QString error;
};

ApiStatus parseGoogleStatus(int httpStatus, const QByteArray &body);
QList<YtPlaylistInfo> parseYoutubePlaylists(const QByteArray &json, QString *pageToken);
QList<YtPlaylistItem> parseYoutubePlaylistItems(const QByteArray &json, QString *pageToken);
QList<YoutubeCandidate> parseYoutubeSearch(const QByteArray &json);
QList<YtVideoInfo> parseYoutubeVideos(const QByteArray &json);
QList<PhotoAlbumInfo> parsePhotoAlbums(const QByteArray &json);
QList<PhotoMediaInfo> parsePhotoMedia(const QByteArray &json, QString *pageToken);
PickerSession parsePickerSession(const QByteArray &json);
QList<PhotoMediaInfo> parsePickerMedia(const QByteArray &json);
QByteArray youtubeInsertBody(const QString &playlistId, const QString &videoId);
QByteArray youtubeCreatePlaylistBody(const QString &title);
QByteArray photoBatchCreateBody(const QString &albumId, const QString &uploadToken, const QString &fileName);
QByteArray photoRemoveBody(const QStringList &mediaItemIds);

class GoogleClient {
public:
    explicit GoogleClient(HttpTransport *transport);
    void setAccessToken(const QByteArray &token);
    ApiStatus lastStatus() const { return status_; }

    YoutubeToken exchangeCode(const QString &code, const QString &clientId, const QString &clientSecret,
                              const QString &redirectUri, const QByteArray &verifier);
    YoutubeToken refresh(const QString &clientId, const QString &clientSecret, const QString &refreshToken);

    QString channelTitle();
    QList<YtPlaylistInfo> youtubePlaylists();
    QList<YtPlaylistItem> youtubeItems(const QString &playlistId);
    QList<YoutubeCandidate> youtubeSearch(const QString &query, qint64 wantedMs);
    QString createYoutubePlaylist(const QString &title);
    QString insertYoutubeItem(const QString &playlistId, const QString &videoId);
    bool deleteYoutubeItem(const QString &playlistItemId);

    QString createPhotoAlbum(const QString &title);
    QList<PhotoAlbumInfo> photoAlbums();
    QList<PhotoMediaInfo> photoAlbumItems(const QString &albumId);
    QString uploadPhoto(const QByteArray &bytes, const QString &mimeType, const QString &fileName);
    QString createPhotoItem(const QString &albumId, const QString &uploadToken, const QString &fileName);
    bool removeFromPhotoAlbum(const QString &albumId, const QStringList &mediaItemIds);

    PickerSession startPicker();
    PickerSession pollPicker(const QString &sessionId);
    QList<PhotoMediaInfo> pickerItems(const QString &sessionId);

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
