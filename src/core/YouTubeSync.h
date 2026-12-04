// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QtGlobal>

namespace lmp {

QString normalizeYoutubeText(const QString &text);
QString youtubeSearchQuery(const QString &artist, const QString &title);
qint64 parseIso8601DurationMs(const QString &text);
bool durationWithinFifteenSeconds(qint64 wantedMs, qint64 foundMs);

// Higher is better. Official, Topic, and VEVO channels score above a plain upload.
// A duration more than 15 seconds off is a low-confidence match.
int youtubeMatchConfidence(const QString &channel, qint64 wantedMs, qint64 foundMs);

struct YoutubeSong {
    qint64 localTrackId = 0;
    QString videoId;
    QString playlistItemId;
    QString title;
    QString artist;
    qint64 durationMs = 0;
};

struct YoutubeCandidate {
    QString videoId;
    QString title;
    QString channel;
    qint64 durationMs = 0;
    int confidence = 0;
    bool needsReview = false;
};

YoutubeCandidate pickYoutubeCandidate(const QList<YoutubeCandidate> &hits, qint64 wantedMs);
qint64 matchLocalSong(const QString &title, const QString &channel, qint64 durationMs,
                      const QList<YoutubeSong> &library, int *confidence);

enum class YoutubeChange { None, Local, Remote, Both };

struct YoutubeSyncInput {
    QList<YoutubeSong> snapshot;
    QList<YoutubeSong> localNow;
    QList<YoutubeSong> remoteNow;
};

struct YoutubeSyncPlan {
    YoutubeChange change = YoutubeChange::None;
    bool conflict = false;
    QString report;
    QList<YoutubeSong> push;
    QList<YoutubeSong> pull;
    QList<YoutubeSong> dropRemote;
    QList<YoutubeSong> dropLocal;
    QList<YoutubeSong> nextSnapshot;
};

// Three-way membership diff. When both sides changed since the snapshot, the
// result is the union and deletions are not applied.
YoutubeSyncPlan planYoutubeSync(const YoutubeSyncInput &input);

class YoutubeQuota {
public:
    static constexpr int kDailyLimit = 10000;
    static constexpr int kSearchCost = 100;
    static constexpr int kWriteCost = 50;
    static constexpr int kListCost = 1;

    explicit YoutubeQuota(int used = 0) : used_(used) {}
    int used() const { return used_; }
    int remaining() const { return qMax(0, kDailyLimit - used_); }
    bool spend(int units);
    QString exhaustedMessage() const;

private:
    int used_ = 0;
};

QByteArray makePkceVerifier();
QByteArray pkceChallengeS256(const QByteArray &verifier);
QString youtubeScope();
QStringList googleAccountScopes(bool youtube);
QString expectedGoogleScopes();
QString youtubeWatchUrl(const QString &videoId);
QString youtubeVideoIdFromUrl(const QString &text);
QString youtubeThumbnailUrl(const QString &videoId);

struct YoutubeImportItem {
    QString videoId;
    QString title;
    QString channel;
    int durationSeconds = -1;
};

struct YoutubeImportPlan {
    QList<YoutubeImportItem> ordered;
    int added = 0;
    int removed = 0;
    QString report;
};

// One-way membership. The result follows YouTube's order. Local-only ids are
// counted as removed and are not kept.
YoutubeImportPlan planYoutubeImport(const QStringList &previousIds, const QList<YoutubeImportItem> &remote);

struct GoogleOAuthClient {
    QString clientId;
    QString clientSecret;
};

// A complete Advanced override wins. Otherwise the client baked into the
// package is used. A half-filled override does not replace it.
GoogleOAuthClient resolveGoogleOAuthClient(const QString &overrideId, const QString &overrideSecret,
                                           const QString &embeddedId, const QString &embeddedSecret);
QString googleSignInUnavailableMessage();
// One Google account. The scope list is whatever features are turned on.
// include_granted_scopes lets a later sign-in add another Google feature.
QUrl googleAuthorizationUrl(const QString &clientId, const QString &redirectUri, const QString &state,
                            const QByteArray &challenge, const QStringList &scopes);

struct YoutubeToken {
    QString accessToken;
    QString refreshToken;
    int expiresIn = 0;
    QString error;
    bool revoked = false;
};

YoutubeToken parseYoutubeToken(const QByteArray &json);

} // namespace lmp
