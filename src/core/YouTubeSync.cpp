// SPDX-License-Identifier: GPL-3.0-or-later

#include "YouTubeSync.h"

#include <QJsonArray>
#include <QSet>
#include <QUrlQuery>

#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QUrl>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

namespace lmp {
namespace {

QString fold(const QString &text)
{
    QString out;
    for (const QChar character : text.trimmed().toLower()) {
        if (character.isLetterOrNumber()) {
            out.append(character);
        } else if (character.isSpace() || character == QLatin1Char('-') || character == QLatin1Char('_')) {
            if (!out.endsWith(QLatin1Char(' '))) {
                out.append(QLatin1Char(' '));
            }
        }
    }
    return out.trimmed();
}

QString pairKey(const YoutubeSong &song)
{
    if (!song.videoId.isEmpty()) {
        return QStringLiteral("v:") + song.videoId;
    }
    if (song.localTrackId > 0) {
        return QStringLiteral("t:") + QString::number(song.localTrackId);
    }
    return QString();
}

QSet<QString> keysOf(const QList<YoutubeSong> &songs)
{
    QSet<QString> keys;
    for (const YoutubeSong &song : songs) {
        const QString key = pairKey(song);
        if (!key.isEmpty()) {
            keys.insert(key);
        }
    }
    return keys;
}

const YoutubeSong *findKey(const QList<YoutubeSong> &songs, const QString &key)
{
    for (const YoutubeSong &song : songs) {
        if (pairKey(song) == key) {
            return &song;
        }
    }
    return nullptr;
}

} // namespace

QString normalizeYoutubeText(const QString &text)
{
    return fold(text);
}

QString youtubeSearchQuery(const QString &artist, const QString &title)
{
    const QString left = artist.trimmed();
    const QString right = title.trimmed();
    if (left.isEmpty()) {
        return right;
    }
    if (right.isEmpty()) {
        return left;
    }
    return left + QStringLiteral(" - ") + right;
}

qint64 parseIso8601DurationMs(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral("^PT(?:(\\d+)H)?(?:(\\d+)M)?(?:(\\d+)S)?$"));
    const QRegularExpressionMatch match = pattern.match(text.trimmed().toUpper());
    if (!match.hasMatch()) {
        return 0;
    }
    const qint64 hours = match.captured(1).toLongLong();
    const qint64 minutes = match.captured(2).toLongLong();
    const qint64 seconds = match.captured(3).toLongLong();
    return ((hours * 60 + minutes) * 60 + seconds) * 1000;
}

bool durationWithinFifteenSeconds(qint64 wantedMs, qint64 foundMs)
{
    if (wantedMs <= 0 || foundMs <= 0) {
        return true;
    }
    return qAbs(wantedMs - foundMs) <= 15000;
}

int youtubeMatchConfidence(const QString &channel, qint64 wantedMs, qint64 foundMs)
{
    const QString name = channel.trimmed().toLower();
    int score = 35;
    if (name.contains(QLatin1String(" - topic")) || name.endsWith(QLatin1String("topic"))) {
        score += 40;
    }
    if (name.contains(QLatin1String("vevo"))) {
        score += 35;
    }
    if (name.contains(QLatin1String("official"))) {
        score += 25;
    }
    if (wantedMs > 0 && foundMs > 0) {
        score += durationWithinFifteenSeconds(wantedMs, foundMs) ? 20 : -40;
    }
    return qBound(0, score, 100);
}

YoutubeCandidate pickYoutubeCandidate(const QList<YoutubeCandidate> &hits, qint64 wantedMs)
{
    YoutubeCandidate best;
    for (YoutubeCandidate hit : hits) {
        hit.confidence = youtubeMatchConfidence(hit.channel, wantedMs, hit.durationMs);
        hit.needsReview = hit.confidence < 75 || !durationWithinFifteenSeconds(wantedMs, hit.durationMs);
        if (best.videoId.isEmpty() || hit.confidence > best.confidence) {
            best = hit;
        }
    }
    return best;
}

qint64 matchLocalSong(const QString &title, const QString &channel, qint64 durationMs,
                      const QList<YoutubeSong> &library, int *confidence)
{
    const QString foldedTitle = fold(title);
    const QString foldedChannel = fold(channel);
    qint64 bestId = 0;
    int best = 0;
    for (const YoutubeSong &song : library) {
        const QString songTitle = fold(song.title);
        const QString songArtist = fold(song.artist);
        if (songTitle.isEmpty() || foldedTitle.isEmpty()) {
            continue;
        }
        const bool titleHit = foldedTitle.contains(songTitle) || songTitle.contains(foldedTitle);
        const bool artistHit = songArtist.isEmpty() || foldedTitle.contains(songArtist) || foldedChannel.contains(songArtist);
        if (!titleHit || !artistHit) {
            continue;
        }
        int score = 60;
        if (durationWithinFifteenSeconds(song.durationMs, durationMs) && song.durationMs > 0 && durationMs > 0) {
            score += 30;
        } else if (song.durationMs > 0 && durationMs > 0) {
            score -= 25;
        }
        if (score > best) {
            best = score;
            bestId = song.localTrackId;
        }
    }
    if (confidence) {
        *confidence = bestId > 0 ? best : 0;
    }
    return best >= 75 ? bestId : 0;
}

YoutubeSyncPlan planYoutubeSync(const YoutubeSyncInput &input)
{
    YoutubeSyncPlan plan;
    const QSet<QString> base = keysOf(input.snapshot);
    const QSet<QString> local = keysOf(input.localNow);
    const QSet<QString> remote = keysOf(input.remoteNow);
    const bool localChanged = local != base;
    const bool remoteChanged = remote != base;
    if (localChanged && remoteChanged) {
        plan.change = YoutubeChange::Both;
        plan.conflict = true;
        plan.report = QStringLiteral("Both copies changed since the last sync. Kept the union and did not delete anything.");
    } else if (localChanged) {
        plan.change = YoutubeChange::Local;
    } else if (remoteChanged) {
        plan.change = YoutubeChange::Remote;
    }
    QSet<QString> next = plan.conflict ? local | remote : (localChanged ? local : remoteChanged ? remote : base);
    if (!localChanged && !remoteChanged) {
        next = base;
    }
    auto consider = [&](const QList<YoutubeSong> &songs, bool pushing) {
        for (const YoutubeSong &song : songs) {
            const QString key = pairKey(song);
            if (key.isEmpty() || !next.contains(key) || base.contains(key)) {
                continue;
            }
            if (pushing) {
                plan.push.append(song);
            } else {
                plan.pull.append(song);
            }
        }
    };
    consider(input.localNow, true);
    consider(input.remoteNow, false);
    if (!plan.conflict) {
        for (const YoutubeSong &song : input.snapshot) {
            const QString key = pairKey(song);
            if (key.isEmpty() || next.contains(key)) {
                continue;
            }
            if (localChanged) {
                plan.dropRemote.append(song);
            } else if (remoteChanged) {
                plan.dropLocal.append(song);
            }
        }
    }
    for (const QString &key : next) {
        if (const YoutubeSong *song = findKey(input.localNow, key)) {
            plan.nextSnapshot.append(*song);
        } else if (const YoutubeSong *song = findKey(input.remoteNow, key)) {
            plan.nextSnapshot.append(*song);
        } else if (const YoutubeSong *song = findKey(input.snapshot, key)) {
            plan.nextSnapshot.append(*song);
        }
    }
    return plan;
}

bool YoutubeQuota::spend(int units)
{
    if (units < 0 || used_ + units > kDailyLimit) {
        return false;
    }
    used_ += units;
    return true;
}

QString YoutubeQuota::exhaustedMessage() const
{
    return QStringLiteral("YouTube quota reached, resume tomorrow.");
}

QByteArray makePkceVerifier()
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";
    QByteArray verifier;
    verifier.resize(64);
    for (int i = 0; i < verifier.size(); ++i) {
        verifier[i] = alphabet[QRandomGenerator::global()->bounded(static_cast<int>(sizeof(alphabet) - 1))];
    }
    return verifier;
}

QByteArray pkceChallengeS256(const QByteArray &verifier)
{
    return QCryptographicHash::hash(verifier, QCryptographicHash::Sha256)
        .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QString youtubeScope()
{
    return QStringLiteral("https://www.googleapis.com/auth/youtube.readonly");
}

QStringList googleAccountScopes(bool youtube)
{
    if (!youtube) {
        return {};
    }
    return {QStringLiteral("openid"), QStringLiteral("email"), youtubeScope()};
}

QString expectedGoogleScopes()
{
    return googleAccountScopes(true).join(QLatin1Char(' '));
}

QString youtubeWatchUrl(const QString &videoId)
{
    return QStringLiteral("https://www.youtube.com/watch?v=%1").arg(videoId.trimmed());
}

QString youtubeVideoIdFromUrl(const QString &text)
{
    const QUrl url(text.trimmed());
    const QString host = url.host().toLower();
    if (host.contains(QLatin1String("youtu.be"))) {
        QString id = url.path();
        if (id.startsWith(QLatin1Char('/'))) {
            id.remove(0, 1);
        }
        const int slash = id.indexOf(QLatin1Char('/'));
        return slash >= 0 ? id.left(slash) : id;
    }
    if (host.contains(QLatin1String("youtube.com"))) {
        const QString fromQuery = QUrlQuery(url).queryItemValue(QStringLiteral("v"));
        if (!fromQuery.isEmpty()) {
            return fromQuery;
        }
        const QString path = url.path();
        const QStringList prefixes = {QStringLiteral("/embed/"), QStringLiteral("/shorts/"), QStringLiteral("/live/")};
        for (const QString &prefix : prefixes) {
            if (path.startsWith(prefix)) {
                QString id = path.mid(prefix.size());
                const int slash = id.indexOf(QLatin1Char('/'));
                return slash >= 0 ? id.left(slash) : id;
            }
        }
    }
    return {};
}

QString youtubeThumbnailUrl(const QString &videoId)
{
    return QStringLiteral("https://i.ytimg.com/vi/%1/hqdefault.jpg").arg(videoId.trimmed());
}

YoutubeImportPlan planYoutubeImport(const QStringList &previousIds, const QList<YoutubeImportItem> &remote)
{
    YoutubeImportPlan plan;
    QSet<QString> before;
    for (const QString &id : previousIds) {
        if (!id.isEmpty()) {
            before.insert(id);
        }
    }
    QSet<QString> after;
    for (const YoutubeImportItem &item : remote) {
        if (item.videoId.isEmpty() || after.contains(item.videoId)) {
            continue;
        }
        after.insert(item.videoId);
        plan.ordered.append(item);
        if (!before.contains(item.videoId)) {
            ++plan.added;
        }
    }
    for (const QString &id : before) {
        if (!after.contains(id)) {
            ++plan.removed;
        }
    }
    plan.report = QStringLiteral("Added %1, removed %2. %3 videos, in YouTube's order.")
                      .arg(plan.added)
                      .arg(plan.removed)
                      .arg(plan.ordered.size());
    return plan;
}

GoogleOAuthClient resolveGoogleOAuthClient(const QString &overrideId, const QString &overrideSecret,
                                           const QString &embeddedId, const QString &embeddedSecret)
{
    GoogleOAuthClient client;
    const QString customId = overrideId.trimmed();
    const QString customSecret = overrideSecret.trimmed();
    if (!customId.isEmpty() && !customSecret.isEmpty()) {
        client.clientId = customId;
        client.clientSecret = customSecret;
        return client;
    }
    const QString builtInId = embeddedId.trimmed();
    const QString builtInSecret = embeddedSecret.trimmed();
    if (!builtInId.isEmpty() && !builtInSecret.isEmpty()) {
        client.clientId = builtInId;
        client.clientSecret = builtInSecret;
    }
    return client;
}

QString googleSignInUnavailableMessage()
{
    return QStringLiteral(
        "This build has no Google sign-in client. Install the published package, or open Advanced and enter a desktop OAuth client.");
}

QUrl googleAuthorizationUrl(const QString &clientId, const QString &redirectUri, const QString &state,
                            const QByteArray &challenge, const QStringList &scopes)
{
    QUrl url(QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client_id"), clientId);
    query.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    query.addQueryItem(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));
    query.addQueryItem(QStringLiteral("include_granted_scopes"), QStringLiteral("true"));
    query.addQueryItem(QStringLiteral("code_challenge"), QString::fromLatin1(challenge));
    query.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    query.addQueryItem(QStringLiteral("state"), state);
    query.addQueryItem(QStringLiteral("access_type"), QStringLiteral("offline"));
    query.addQueryItem(QStringLiteral("prompt"), QStringLiteral("consent"));
    url.setQuery(query);
    return url;
}

YoutubeToken parseYoutubeToken(const QByteArray &json)
{
    YoutubeToken token;
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    token.accessToken = object.value(QStringLiteral("access_token")).toString();
    token.refreshToken = object.value(QStringLiteral("refresh_token")).toString();
    token.expiresIn = object.value(QStringLiteral("expires_in")).toInt();
    const QString error = object.value(QStringLiteral("error")).toString();
    if (!error.isEmpty()) {
        token.error = object.value(QStringLiteral("error_description")).toString(error);
        token.revoked = error == QLatin1String("invalid_grant");
    } else if (token.accessToken.isEmpty()) {
        token.error = QStringLiteral("YouTube did not return an access token.");
    }
    return token;
}

} // namespace lmp
