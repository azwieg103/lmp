// SPDX-License-Identifier: GPL-3.0-or-later

#include "Metadata.h"

#include "TagReader.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrlQuery>

#include <algorithm>

namespace lmp {
namespace {

int durationTolerance(qint64 durationMs)
{
    const qint64 percent = durationMs / 30;
    return static_cast<int>(percent > 2000 ? percent : 2000);
}

bool durationClose(qint64 localMs, int remoteMs)
{
    if (localMs <= 0 || remoteMs <= 0) {
        return false;
    }
    return qAbs(localMs - remoteMs) <= durationTolerance(localMs);
}

int textScore(const QString &left, const QString &right, int exact, int partial)
{
    const QString a = metadataKey(left);
    const QString b = metadataKey(right);
    if (a.isEmpty() || b.isEmpty()) {
        return 0;
    }
    if (a == b) {
        return exact;
    }
    if (a.contains(b) || b.contains(a)) {
        return partial;
    }
    return 0;
}

int pairScore(const LocalTrackInfo &local, const CatalogTrack &remote)
{
    int score = durationClose(local.durationMs, remote.durationMs) ? 60 : 0;
    score += textScore(local.title, remote.title, 40, 20);
    return score;
}

struct Pairing {
    int localIndex = -1;
    int remoteIndex = -1;
    int score = 0;
};

QList<Pairing> pairTracks(const QList<LocalTrackInfo> &local, const QList<CatalogTrack> &remote)
{
    QList<Pairing> ranked;
    for (int i = 0; i < local.size(); ++i) {
        for (int j = 0; j < remote.size(); ++j) {
            const int score = pairScore(local.at(i), remote.at(j));
            if (score >= 60) {
                ranked.append({i, j, score});
            }
        }
    }
    std::sort(ranked.begin(), ranked.end(), [](const Pairing &a, const Pairing &b) { return a.score > b.score; });
    QList<Pairing> chosen;
    QList<int> usedLocal;
    QList<int> usedRemote;
    for (const Pairing &pair : ranked) {
        if (usedLocal.contains(pair.localIndex) || usedRemote.contains(pair.remoteIndex)) {
            continue;
        }
        usedLocal.append(pair.localIndex);
        usedRemote.append(pair.remoteIndex);
        chosen.append(pair);
    }
    return chosen;
}

int releaseScore(const QList<LocalTrackInfo> &tracks, const CatalogRelease &release, const QList<Pairing> &pairs,
                 const QList<FingerprintHit> &fingerprints)
{
    if (tracks.isEmpty()) {
        return 0;
    }
    const QString album = tracks.first().album;
    const QString artist = tracks.first().albumArtist.isEmpty() ? tracks.first().artist : tracks.first().albumArtist;
    int score = textScore(album, release.title, 40, 20);
    score += textScore(artist, release.artist, 30, 15);
    if (release.tracks.size() == tracks.size()) {
        score += 10;
    }
    score += (20 * pairs.size()) / tracks.size();
    for (const FingerprintHit &hit : fingerprints) {
        if (hit.score < 80) {
            continue;
        }
        if (metadataKey(hit.album) == metadataKey(release.title) || (!hit.releaseMbid.isEmpty() && hit.releaseMbid == release.mbid)) {
            score += 10;
            break;
        }
    }
    return qMin(score, 100);
}

bool sameText(const QString &left, const QString &right)
{
    return metadataKey(left) == metadataKey(right);
}

ProposedInfo proposalFor(const LocalTrackInfo &local, const CatalogRelease &release, const CatalogTrack *paired)
{
    ProposedInfo fields;
    fields.title = paired && !paired->title.isEmpty() ? paired->title : local.title;
    fields.artist = paired && !paired->artist.isEmpty() ? paired->artist : (local.artist.isEmpty() ? release.artist : local.artist);
    fields.albumArtist = release.artist.isEmpty() ? local.albumArtist : release.artist;
    fields.album = release.title.isEmpty() ? local.album : release.title;
    fields.genre = release.genre.isEmpty() ? local.genre : release.genre;
    fields.year = release.year > 0 ? release.year : local.year;
    fields.trackNumber = paired && paired->trackNumber > 0 ? paired->trackNumber : local.trackNumber;
    fields.discNumber = paired && paired->discNumber > 0 ? paired->discNumber : local.discNumber;
    return fields;
}

bool proposalChanges(const LocalTrackInfo &local, const ProposedInfo &fields)
{
    return !sameText(local.title, fields.title) || !sameText(local.artist, fields.artist)
        || !sameText(local.albumArtist, fields.albumArtist) || !sameText(local.album, fields.album)
        || !sameText(local.genre, fields.genre) || local.year != fields.year || local.trackNumber != fields.trackNumber
        || local.discNumber != fields.discNumber;
}

Tags tagsFromTrack(const TrackRecord &track)
{
    Tags tags;
    tags.title = track.title;
    tags.artist = track.artist;
    tags.albumArtist = track.albumArtist;
    tags.album = track.album;
    tags.genre = track.genre;
    tags.composer = track.composer;
    tags.year = track.year;
    tags.trackNumber = track.trackNumber;
    tags.discNumber = track.discNumber;
    tags.ok = true;
    return tags;
}

bool writeIfEnabled(const TrackRecord &track, bool writeFiles, QString *error)
{
    if (!writeFiles) {
        return true;
    }
    if (track.path.isEmpty() || !QFileInfo::exists(track.path)) {
        return true;
    }
    QString writeError;
    if (!writeTags(track.path, tagsFromTrack(track), &writeError)) {
        if (error) {
            *error = writeError;
        }
        return false;
    }
    return QFileInfo::exists(track.path);
}

QString firstCredit(const QJsonArray &credits)
{
    if (credits.isEmpty()) {
        return {};
    }
    return credits.at(0).toObject().value(QStringLiteral("name")).toString();
}

} // namespace

QString metadataKey(const QString &text)
{
    QString key = text.trimmed().toLower();
    key.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    if (key.startsWith(QStringLiteral("the "))) {
        key = key.mid(4);
    }
    return key;
}

QUrl musicBrainzReleaseLookupUrl(const QString &mbid)
{
    QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/release/") + mbid);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("inc"), QStringLiteral("recordings+artists+tags"));
    query.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    url.setQuery(query);
    return url;
}

CatalogRelease parseMusicBrainzRelease(const QByteArray &json, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) {
            *error = parseError.errorString();
        }
        return {};
    }
    const QJsonObject object = document.object();
    CatalogRelease release;
    release.mbid = object.value(QStringLiteral("id")).toString();
    release.title = object.value(QStringLiteral("title")).toString();
    release.artist = firstCredit(object.value(QStringLiteral("artist-credit")).toArray());
    release.year = object.value(QStringLiteral("date")).toString().left(4).toInt();
    int bestCount = -1;
    const QJsonArray tags = object.value(QStringLiteral("tags")).toArray();
    for (const QJsonValue &value : tags) {
        const QJsonObject tag = value.toObject();
        const int count = tag.value(QStringLiteral("count")).toInt();
        if (count >= bestCount && !tag.value(QStringLiteral("name")).toString().isEmpty()) {
            bestCount = count;
            release.genre = tag.value(QStringLiteral("name")).toString();
        }
    }
    const QJsonArray media = object.value(QStringLiteral("media")).toArray();
    for (const QJsonValue &mediumValue : media) {
        const QJsonObject medium = mediumValue.toObject();
        const int disc = medium.value(QStringLiteral("position")).toInt(1);
        const QJsonArray tracks = medium.value(QStringLiteral("tracks")).toArray();
        for (const QJsonValue &trackValue : tracks) {
            const QJsonObject track = trackValue.toObject();
            const QJsonObject recording = track.value(QStringLiteral("recording")).toObject();
            CatalogTrack item;
            item.title = track.value(QStringLiteral("title")).toString();
            if (item.title.isEmpty()) {
                item.title = recording.value(QStringLiteral("title")).toString();
            }
            item.artist = firstCredit(recording.value(QStringLiteral("artist-credit")).toArray());
            if (item.artist.isEmpty()) {
                item.artist = release.artist;
            }
            item.trackNumber = track.value(QStringLiteral("position")).toInt();
            item.discNumber = disc > 0 ? disc : 1;
            item.durationMs = track.value(QStringLiteral("length")).toInt();
            if (item.durationMs <= 0) {
                item.durationMs = recording.value(QStringLiteral("length")).toInt();
            }
            release.tracks.append(item);
        }
    }
    return release;
}

QUrl acoustIdLookupUrl(const QString &clientKey, const QString &fingerprint, int durationSeconds)
{
    QUrl url(QStringLiteral("https://api.acoustid.org/v2/lookup"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client"), clientKey);
    query.addQueryItem(QStringLiteral("meta"), QStringLiteral("recordings+releasegroups"));
    query.addQueryItem(QStringLiteral("duration"), QString::number(durationSeconds));
    query.addQueryItem(QStringLiteral("fingerprint"), fingerprint);
    url.setQuery(query);
    return url;
}

QList<FingerprintHit> parseAcoustIdLookup(const QByteArray &json, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) {
            *error = parseError.errorString();
        }
        return {};
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("status")).toString() != QLatin1String("ok")) {
        if (error) {
            *error = root.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
        }
        return {};
    }
    QList<FingerprintHit> hits;
    const QJsonArray results = root.value(QStringLiteral("results")).toArray();
    for (const QJsonValue &resultValue : results) {
        const QJsonObject result = resultValue.toObject();
        const int score = qRound(result.value(QStringLiteral("score")).toDouble() * 100.0);
        const QJsonArray recordings = result.value(QStringLiteral("recordings")).toArray();
        for (const QJsonValue &recordingValue : recordings) {
            const QJsonObject recording = recordingValue.toObject();
            FingerprintHit hit;
            hit.score = score;
            hit.title = recording.value(QStringLiteral("title")).toString();
            const QJsonArray artists = recording.value(QStringLiteral("artists")).toArray();
            if (!artists.isEmpty()) {
                hit.artist = artists.at(0).toObject().value(QStringLiteral("name")).toString();
            }
            const QJsonArray groups = recording.value(QStringLiteral("releasegroups")).toArray();
            if (!groups.isEmpty()) {
                hit.album = groups.at(0).toObject().value(QStringLiteral("title")).toString();
                hit.releaseMbid = groups.at(0).toObject().value(QStringLiteral("id")).toString();
            }
            hits.append(hit);
        }
    }
    return hits;
}

FpcalcResult parseFpcalcJson(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        return {};
    }
    FpcalcResult result;
    result.fingerprint = document.object().value(QStringLiteral("fingerprint")).toString();
    result.durationSeconds = qRound(document.object().value(QStringLiteral("duration")).toDouble());
    result.ok = !result.fingerprint.isEmpty() && result.durationSeconds > 0;
    return result;
}

QString fpcalcProgram()
{
    return QStandardPaths::findExecutable(QStringLiteral("fpcalc"));
}

MetadataPlan planAlbumInfo(const QList<LocalTrackInfo> &tracks, const QList<CatalogRelease> &candidates,
                           const QList<FingerprintHit> &fingerprints)
{
    MetadataPlan plan;
    if (tracks.isEmpty()) {
        return plan;
    }
    int bestScore = 0;
    int bestIndex = -1;
    QList<Pairing> bestPairs;
    for (int i = 0; i < candidates.size(); ++i) {
        const QList<Pairing> pairs = pairTracks(tracks, candidates.at(i).tracks);
        const int score = releaseScore(tracks, candidates.at(i), pairs, fingerprints);
        if (score > bestScore) {
            bestScore = score;
            bestIndex = i;
            bestPairs = pairs;
        }
    }
    auto add = [&plan](const InfoProposal &proposal, bool automatic) {
        if (automatic) {
            plan.automatic.append(proposal);
        } else {
            plan.review.append(proposal);
        }
    };
    if (bestIndex >= 0 && bestScore >= kMetadataReviewConfidence) {
        const CatalogRelease &release = candidates.at(bestIndex);
        const bool automatic = bestScore >= kMetadataAutoConfidence;
        QList<int> pairedLocal;
        for (const Pairing &pair : bestPairs) {
            pairedLocal.append(pair.localIndex);
            InfoProposal proposal;
            proposal.trackId = tracks.at(pair.localIndex).id;
            proposal.confidence = bestScore;
            proposal.reason = automatic ? QStringLiteral("MusicBrainz release matches the album, artist, and durations.")
                                        : QStringLiteral("MusicBrainz release is a possible match. Review it before applying.");
            proposal.fields = proposalFor(tracks.at(pair.localIndex), release, &release.tracks.at(pair.remoteIndex));
            if (proposalChanges(tracks.at(pair.localIndex), proposal.fields)) {
                add(proposal, automatic);
            }
        }
        for (int i = 0; i < tracks.size(); ++i) {
            if (pairedLocal.contains(i)) {
                continue;
            }
            InfoProposal proposal;
            proposal.trackId = tracks.at(i).id;
            proposal.confidence = bestScore;
            proposal.reason = QStringLiteral("Album match did not line up with one release track. Album fields only.");
            proposal.fields = proposalFor(tracks.at(i), release, nullptr);
            if (proposalChanges(tracks.at(i), proposal.fields)) {
                add(proposal, automatic);
            }
        }
    }
    for (const FingerprintHit &hit : fingerprints) {
        if (hit.trackId <= 0 || hit.score < kMetadataReviewConfidence || hit.title.isEmpty()) {
            continue;
        }
        const auto existing = std::find_if(plan.automatic.begin(), plan.automatic.end(),
                                            [&hit](const InfoProposal &proposal) { return proposal.trackId == hit.trackId; });
        if (existing != plan.automatic.end()) {
            continue;
        }
        const auto queued = std::find_if(plan.review.begin(), plan.review.end(),
                                         [&hit](const InfoProposal &proposal) { return proposal.trackId == hit.trackId; });
        if (queued != plan.review.end()) {
            continue;
        }
        const LocalTrackInfo *local = nullptr;
        for (const LocalTrackInfo &track : tracks) {
            if (track.id == hit.trackId) {
                local = &track;
                break;
            }
        }
        if (!local) {
            continue;
        }
        InfoProposal proposal;
        proposal.trackId = hit.trackId;
        proposal.confidence = hit.score;
        proposal.reason = QStringLiteral("AcoustID fingerprint.");
        proposal.fields.title = hit.title;
        proposal.fields.artist = hit.artist.isEmpty() ? local->artist : hit.artist;
        proposal.fields.albumArtist = hit.artist.isEmpty() ? local->albumArtist : hit.artist;
        proposal.fields.album = hit.album.isEmpty() ? local->album : hit.album;
        proposal.fields.genre = local->genre;
        proposal.fields.year = local->year;
        proposal.fields.trackNumber = local->trackNumber;
        proposal.fields.discNumber = local->discNumber;
        if (!proposalChanges(*local, proposal.fields)) {
            continue;
        }
        const bool titlesAgree = local->title.isEmpty() || textScore(local->title, hit.title, 40, 20) > 0;
        add(proposal, hit.score >= 95 && titlesAgree);
    }
    return plan;
}

bool applyInfoProposal(Database *database, const InfoProposal &proposal, bool writeFiles, QString *error)
{
    if (!database) {
        return false;
    }
    TrackRecord track = database->track(proposal.trackId);
    if (track.id <= 0) {
        if (error) {
            *error = QStringLiteral("That track is not in the library.");
        }
        return false;
    }
    if (!database->rememberOriginal(track)) {
        if (error) {
            *error = QStringLiteral("The original tags could not be saved.");
        }
        return false;
    }
    track.title = proposal.fields.title;
    track.artist = proposal.fields.artist;
    track.albumArtist = proposal.fields.albumArtist;
    track.album = proposal.fields.album;
    track.genre = proposal.fields.genre;
    track.year = proposal.fields.year;
    track.trackNumber = proposal.fields.trackNumber;
    track.discNumber = proposal.fields.discNumber;
    if (!database->updateTrackMedia(track)) {
        if (error) {
            *error = QStringLiteral("The library row could not be updated.");
        }
        return false;
    }
    Database::ReviewRow row;
    row.trackId = track.id;
    row.confidence = proposal.confidence;
    row.status = QStringLiteral("applied");
    row.title = proposal.fields.title;
    row.artist = proposal.fields.artist;
    row.albumArtist = proposal.fields.albumArtist;
    row.album = proposal.fields.album;
    row.genre = proposal.fields.genre;
    row.year = proposal.fields.year;
    row.trackNumber = proposal.fields.trackNumber;
    row.discNumber = proposal.fields.discNumber;
    database->replaceMetadataReview(row);
    return writeIfEnabled(track, writeFiles, error);
}

bool queueInfoProposal(Database *database, const InfoProposal &proposal)
{
    if (!database) {
        return false;
    }
    Database::ReviewRow row;
    row.trackId = proposal.trackId;
    row.confidence = proposal.confidence;
    row.status = QStringLiteral("pending");
    row.title = proposal.fields.title;
    row.artist = proposal.fields.artist;
    row.albumArtist = proposal.fields.albumArtist;
    row.album = proposal.fields.album;
    row.genre = proposal.fields.genre;
    row.year = proposal.fields.year;
    row.trackNumber = proposal.fields.trackNumber;
    row.discNumber = proposal.fields.discNumber;
    return database->replaceMetadataReview(row);
}

bool revertTrackInfo(Database *database, qint64 trackId, bool writeFiles, QString *error)
{
    if (!database) {
        return false;
    }
    const Database::SavedTrackInfo original = database->trackOriginal(trackId);
    if (!original.found) {
        if (error) {
            *error = QStringLiteral("This track has no saved original tags.");
        }
        return false;
    }
    TrackRecord track = database->track(trackId);
    if (track.id <= 0) {
        return false;
    }
    track.title = original.title;
    track.artist = original.artist;
    track.albumArtist = original.albumArtist;
    track.album = original.album;
    track.genre = original.genre;
    track.year = original.year;
    track.trackNumber = original.trackNumber;
    track.discNumber = original.discNumber;
    if (!database->updateTrackMedia(track)) {
        return false;
    }
    database->forgetOriginal(trackId);
    database->dismissMetadataReviews(trackId);
    return writeIfEnabled(track, writeFiles, error);
}

} // namespace lmp
