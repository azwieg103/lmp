// SPDX-License-Identifier: GPL-3.0-or-later

#include "StreamServer.h"
#include "CastSession.h"

#include <QDateTime>
#include <QProcess>
#include <QRegularExpression>

#include "MediaLibrary.h"

#include <QFile>
#include <QSet>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUdpSocket>
#include <QUrl>
#include <QUuid>
#include <QXmlStreamReader>

namespace lmp {
namespace {

const char kSsdpAddress[] = "239.255.255.250";

QString idPart(const QString &text)
{
    return QString::fromUtf8(QUrl::toPercentEncoding(text));
}

QString fromId(const QString &text)
{
    return QUrl::fromPercentEncoding(text.toUtf8());
}

DlnaObject container(const QString &id, const QString &parent, const QString &title, int children)
{
    DlnaObject object;
    object.id = id;
    object.parentId = parent;
    object.title = title;
    object.container = true;
    object.childCount = children;
    return object;
}

DlnaObject trackObject(const TrackRecord &track, const QString &parent, const QString &baseUrl)
{
    DlnaObject object;
    object.id = QStringLiteral("track/%1").arg(track.id);
    object.parentId = parent;
    object.title = track.title.isEmpty() ? QFileInfo(track.path).completeBaseName() : track.title;
    object.artist = track.artist;
    object.album = track.album;
    object.genre = track.genre;
    object.durationMs = track.durationMs;
    object.sizeBytes = track.sizeBytes > 0 ? track.sizeBytes : QFileInfo(track.path).size();
    object.mime = dlnaMimeForExtension(QFileInfo(track.path).suffix());
    object.resourceUrl = baseUrl + QStringLiteral("/media/%1").arg(track.id);
    if (!track.artworkPath.isEmpty() && QFileInfo::exists(track.artworkPath)) {
        object.artUrl = baseUrl + QStringLiteral("/art/%1").arg(track.id);
    }
    return object;
}

DlnaObject fileObject(const QString &path, const QString &parent, const QString &baseUrl, bool picture)
{
    DlnaObject object;
    const QFileInfo info(path);
    object.id = (picture ? QStringLiteral("picture/") : QStringLiteral("video/"))
        + QString::fromUtf8(QUrl::toPercentEncoding(info.absoluteFilePath()));
    object.parentId = parent;
    object.title = info.fileName();
    object.sizeBytes = info.size();
    object.mime = libraryMediaMime(path);
    object.upnpClass = picture ? QStringLiteral("object.item.imageItem.photo")
                               : QStringLiteral("object.item.videoItem");
    object.resourceUrl = baseUrl + QStringLiteral("/library/")
        + QString::fromUtf8(QUrl::toPercentEncoding(info.absoluteFilePath()));
    return object;
}

QList<DlnaObject> mediaFolderObjects(const QString &root, bool pictures, bool recursive, const QString &baseUrl)
{
    QList<DlnaObject> objects;
    const QString parent = pictures ? QStringLiteral("pictures") : QStringLiteral("videos");
    const QStringList files = listMediaFiles(root, pictures ? pictureExtensions() : videoExtensions(), recursive);
    for (const QString &path : files) {
        objects.append(fileObject(path, parent, baseUrl, pictures));
    }
    return objects;
}

QList<DlnaObject> browseChildren(Database *database, const QString &objectId, const QString &baseUrl,
                                 const QString &picturesFolder, const QString &videosFolder, bool videoSubfolders)
{
    QList<DlnaObject> objects;
    if (!database) {
        return objects;
    }
    const QList<TrackRecord> all = database->allTracks();
    if (objectId == QLatin1String("0")) {
        objects.append(container(QStringLiteral("music"), QStringLiteral("0"), QStringLiteral("All Music"), all.size()));
        objects.append(container(QStringLiteral("artists"), QStringLiteral("0"), QStringLiteral("Artist"),
                                 database->distinctArtists().size()));
        objects.append(container(QStringLiteral("albums"), QStringLiteral("0"), QStringLiteral("Album"),
                                 database->distinctAlbums().size()));
        objects.append(container(QStringLiteral("genres"), QStringLiteral("0"), QStringLiteral("Genre"),
                                 database->distinctGenres().size()));
        objects.append(container(QStringLiteral("playlists"), QStringLiteral("0"), QStringLiteral("Playlists"),
                                 database->playlists().size()));
        objects.append(container(QStringLiteral("pictures"), QStringLiteral("0"), QStringLiteral("Pictures"),
                                 listMediaFiles(picturesFolder, pictureExtensions(), true).size()));
        objects.append(container(QStringLiteral("videos"), QStringLiteral("0"), QStringLiteral("Videos"),
                                 listMediaFiles(videosFolder, videoExtensions(), videoSubfolders).size()));
        return objects;
    }
    if (objectId == QLatin1String("pictures")) {
        return mediaFolderObjects(picturesFolder, true, true, baseUrl);
    }
    if (objectId == QLatin1String("videos")) {
        return mediaFolderObjects(videosFolder, false, videoSubfolders, baseUrl);
    }
    if (objectId == QLatin1String("music")) {
        for (const TrackRecord &track : all) {
            objects.append(trackObject(track, objectId, baseUrl));
        }
        return objects;
    }
    if (objectId == QLatin1String("artists")) {
        for (const QString &name : database->distinctArtists()) {
            objects.append(container(QStringLiteral("artist/") + idPart(name), objectId, name,
                                     database->tracksForArtist(name).size()));
        }
        return objects;
    }
    if (objectId == QLatin1String("albums")) {
        for (const QString &name : database->distinctAlbums()) {
            objects.append(container(QStringLiteral("album/") + idPart(name), objectId, name,
                                     database->tracksForAlbum(name).size()));
        }
        return objects;
    }
    if (objectId == QLatin1String("genres")) {
        for (const QString &name : database->distinctGenres()) {
            objects.append(container(QStringLiteral("genre/") + idPart(name), objectId, name,
                                     database->tracksForGenre(name).size()));
        }
        return objects;
    }
    if (objectId == QLatin1String("playlists")) {
        for (const PlaylistRecord &playlist : database->playlists()) {
            objects.append(container(QStringLiteral("playlist/%1").arg(playlist.id), objectId, playlist.name,
                                     database->playlistItems(playlist.id).size()));
        }
        return objects;
    }
    if (objectId.startsWith(QLatin1String("artist/"))) {
        const QString name = fromId(objectId.mid(7));
        QSet<QString> albums;
        for (const TrackRecord &track : database->tracksForArtist(name)) {
            if (!track.album.isEmpty()) {
                albums.insert(track.album);
            }
            objects.append(trackObject(track, objectId, baseUrl));
        }
        Q_UNUSED(albums);
        return objects;
    }
    if (objectId.startsWith(QLatin1String("album/"))) {
        const QString name = fromId(objectId.mid(6));
        for (const TrackRecord &track : database->tracksForAlbum(name)) {
            objects.append(trackObject(track, objectId, baseUrl));
        }
        return objects;
    }
    if (objectId.startsWith(QLatin1String("genre/"))) {
        const QString name = fromId(objectId.mid(6));
        for (const TrackRecord &track : database->tracksForGenre(name)) {
            objects.append(trackObject(track, objectId, baseUrl));
        }
        return objects;
    }
    if (objectId.startsWith(QLatin1String("playlist/"))) {
        const qint64 id = objectId.mid(9).toLongLong();
        for (const PlaylistItemRecord &item : database->playlistItems(id)) {
            objects.append(trackObject(item.track, objectId, baseUrl));
        }
        return objects;
    }
    if (objectId.startsWith(QLatin1String("track/"))) {
        const TrackRecord track = database->track(objectId.mid(6).toLongLong());
        if (track.id > 0) {
            objects.append(trackObject(track, QStringLiteral("music"), baseUrl));
        }
    }
    return objects;
}

} // namespace

DlnaHttpResult handleDlnaRequest(Database *database, const HttpRequest &request, const QString &peer,
                                 const StreamPolicy &policy, const QString &friendlyName, const QString &uuid,
                                 const QString &baseUrl, int updateId, const QString &picturesFolder,
                                 const QString &videosFolder, bool videoSubfolders)
{
    DlnaHttpResult result;
    if (!request.complete) {
        result.status = 400;
        result.body = "Bad request";
        return result;
    }
    if (!streamAccessAllowed(peer, policy)) {
        result.status = 403;
        result.body = "This media server only answers devices allowed on the local network.";
        return result;
    }
    const QString method = request.method;
    if (method == QLatin1String("OPTIONS") &&
        (request.path.startsWith(QLatin1String("/media/")) || request.path.startsWith(QLatin1String("/library/")))) {
        result.status = 200;
        return result;
    }
    if (method != QLatin1String("GET") && method != QLatin1String("HEAD") && method != QLatin1String("POST")) {
        result.status = 405;
        result.body = "Linux Media Player serves media read-only.";
        return result;
    }
    result.headOnly = method == QLatin1String("HEAD");
    if (method == QLatin1String("POST")) {
        if (request.path != QLatin1String("/control/contentdirectory")
            && request.path != QLatin1String("/control/connectionmanager")) {
            result.status = 404;
            result.body = "No control endpoint.";
            return result;
        }
        const SoapRequest soap = parseDlnaSoap(request.body, httpHeader(request, QStringLiteral("soapaction")));
        if (!soap.readOnly) {
            result.status = 500;
            result.contentType = "text/xml; charset=utf-8";
            result.body = dlnaSoapFault(401, QStringLiteral("Invalid Action"));
            return result;
        }
        result.status = 200;
        result.contentType = "text/xml; charset=utf-8";
        const QString connection = QStringLiteral("urn:schemas-upnp-org:service:ConnectionManager:1");
        if (soap.action == QLatin1String("GetProtocolInfo")) {
            result.body = dlnaSimpleResponse(soap.action, {
                {QStringLiteral("Source"),
                 QStringLiteral("http-get:*:audio/mpeg:*,http-get:*:audio/flac:*,http-get:*:audio/ogg:*,"
                                "http-get:*:audio/mp4:*,http-get:*:audio/wav:*,http-get:*:audio/x-ms-wma:*,"
                                "http-get:*:video/mp4:*,http-get:*:video/webm:*,http-get:*:video/x-matroska:*")},
                {QStringLiteral("Sink"), QString()}}, connection);
            return result;
        }
        if (soap.action == QLatin1String("GetCurrentConnectionIDs")) {
            result.body = dlnaSimpleResponse(soap.action, {{QStringLiteral("ConnectionIDs"), QStringLiteral("0")}}, connection);
            return result;
        }
        if (soap.action == QLatin1String("GetCurrentConnectionInfo")) {
            result.body = dlnaSimpleResponse(soap.action, {{QStringLiteral("RcsID"), QStringLiteral("0")},
                                                           {QStringLiteral("AVTransportID"), QStringLiteral("0")},
                                                           {QStringLiteral("ProtocolInfo"), QString()},
                                                           {QStringLiteral("PeerConnectionManager"), QString()},
                                                           {QStringLiteral("PeerConnectionID"), QStringLiteral("-1")},
                                                           {QStringLiteral("Direction"), QStringLiteral("Output")},
                                                           {QStringLiteral("Status"), QStringLiteral("OK")}}, connection);
            return result;
        }
        if (soap.action == QLatin1String("GetSearchCapabilities") || soap.action == QLatin1String("Search")) {
            if (soap.action == QLatin1String("Search")) {
                result.body = dlnaBrowseResponse(dlnaDidl({}), 0, 0, updateId);
            } else {
                result.body = dlnaSimpleResponse(soap.action, {{QStringLiteral("SearchCaps"), QString()}});
            }
            return result;
        }
        if (soap.action == QLatin1String("GetSortCapabilities")) {
            result.body = dlnaSimpleResponse(soap.action, {{QStringLiteral("SortCaps"), QString()}});
            return result;
        }
        if (soap.action == QLatin1String("GetSystemUpdateID")) {
            result.body = dlnaSimpleResponse(soap.action, {{QStringLiteral("Id"), QString::number(updateId)}});
            return result;
        }
        QList<DlnaObject> objects = browseChildren(database, soap.objectId, baseUrl, picturesFolder, videosFolder,
                                                    videoSubfolders);
        if (soap.browseFlag == QLatin1String("BrowseMetadata")) {
            if (soap.objectId == QLatin1String("0")) {
                objects = {container(QStringLiteral("0"), QStringLiteral("-1"), friendlyName, 7)};
            } else if (objects.isEmpty() && soap.objectId.startsWith(QLatin1String("track/"))) {
                objects = browseChildren(database, soap.objectId, baseUrl, picturesFolder, videosFolder, videoSubfolders);
            }
        }
        const int total = objects.size();
        if (soap.startIndex > 0 && soap.startIndex < objects.size()) {
            objects = objects.mid(soap.startIndex);
        } else if (soap.startIndex >= objects.size() && !(soap.browseFlag == QLatin1String("BrowseMetadata"))) {
            objects.clear();
        }
        if (soap.requestedCount > 0 && objects.size() > soap.requestedCount) {
            objects = objects.mid(0, soap.requestedCount);
        }
        result.body = dlnaBrowseResponse(dlnaDidl(objects), objects.size(), total, updateId);
        return result;
    }

    if (request.path == QLatin1String("/") || request.path == QLatin1String("/description.xml")) {
        result.status = 200;
        result.contentType = "text/xml; charset=utf-8";
        result.body = dlnaDeviceDescription(friendlyName, uuid, baseUrl);
        return result;
    }
    if (request.path == QLatin1String("/scpd/contentdirectory.xml")) {
        result.status = 200;
        result.contentType = "text/xml; charset=utf-8";
        result.body = dlnaContentDirectoryScpd();
        return result;
    }
    if (request.path == QLatin1String("/scpd/connectionmanager.xml")) {
        result.status = 200;
        result.contentType = "text/xml; charset=utf-8";
        result.body = dlnaConnectionManagerScpd();
        return result;
    }

    qint64 mediaId = -1;
    QString filePath;
    if (request.path.startsWith(QLatin1String("/library/"))) {
        filePath = QUrl::fromPercentEncoding(request.path.mid(9).toUtf8());
        if (!mediaFileAllowed(filePath, picturesFolder, videosFolder, videoSubfolders)) {
            result.status = 404;
            result.body = "Not found";
            return result;
        }
        const QFileInfo libraryInfo(filePath);
        const qint64 librarySize = libraryInfo.size();
        const ByteRange libraryRange = parseByteRange(httpHeader(request, QStringLiteral("range")), librarySize);
        if (httpHeader(request, QStringLiteral("range")).startsWith(QLatin1String("bytes=")) && !libraryRange.present) {
            result.status = 416;
            result.body = "Bad range";
            return result;
        }
        result.status = libraryRange.present ? 206 : 200;
        result.contentType = libraryMediaMime(filePath).toUtf8();
        result.filePath = libraryInfo.absoluteFilePath();
        result.offset = libraryRange.present ? libraryRange.start : 0;
        result.length = libraryRange.present ? (libraryRange.end - libraryRange.start + 1) : librarySize;
        result.headOnly = method == QLatin1String("HEAD");
        return result;
    }
    if (request.path.startsWith(QLatin1String("/media/"))) {
        mediaId = request.path.mid(7).toLongLong();
        const TrackRecord track = database ? database->track(mediaId) : TrackRecord{};
        filePath = track.path;
    } else if (request.path.startsWith(QLatin1String("/art/"))) {
        mediaId = request.path.mid(5).toLongLong();
        const TrackRecord track = database ? database->track(mediaId) : TrackRecord{};
        filePath = track.artworkPath;
    } else {
        result.status = 404;
        result.body = "Not found";
        return result;
    }
    const QFileInfo info(filePath);
    if (mediaId <= 0 || filePath.isEmpty() || !info.isFile() || info.isSymLink()) {
        result.status = 404;
        result.body = "Not found";
        return result;
    }
    const qint64 size = info.size();
    const ByteRange range = parseByteRange(httpHeader(request, QStringLiteral("range")), size);
    if (httpHeader(request, QStringLiteral("range")).startsWith(QLatin1String("bytes=")) && !range.present) {
        result.status = 416;
        result.body = "Bad range";
        return result;
    }
    result.status = range.present ? 206 : 200;
    result.contentType = dlnaMimeForExtension(info.suffix()).toUtf8();
    result.filePath = info.absoluteFilePath();
    result.offset = range.present ? range.start : 0;
    result.length = range.present ? (range.end - range.start + 1) : size;
    return result;
}

StreamServer::StreamServer(Database *database, QObject *parent)
    : QObject(parent)
    , database_(database)
    , uuid_(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
}

void StreamServer::setFriendlyName(const QString &name)
{
    friendlyName_ = name.trimmed().isEmpty() ? QStringLiteral("Zwiegnet LMP") : name.trimmed();
}

void StreamServer::setUuid(const QString &uuid)
{
    if (!uuid.trimmed().isEmpty()) {
        uuid_ = uuid.trimmed();
    }
}

void StreamServer::setPolicy(const StreamPolicy &policy)
{
    policy_ = policy;
}

void StreamServer::setMediaFolders(const QString &picturesFolder, const QString &videosFolder, bool videoSubfolders)
{
    picturesFolder_ = picturesFolder;
    videosFolder_ = videosFolder;
    videoSubfolders_ = videoSubfolders;
}

QString StreamServer::friendlyName() const
{
    return friendlyName_;
}

StreamPolicy StreamServer::policy() const
{
    return policy_;
}

QString StreamServer::lanAddress() const
{
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        if (!(iface.flags() & QNetworkInterface::IsUp) || !(iface.flags() & QNetworkInterface::IsRunning)) {
            continue;
        }
        if (iface.flags() & QNetworkInterface::IsLoopBack) {
            continue;
        }
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            const QString ip = entry.ip().toString();
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol && isLocalNetworkAddress(ip)) {
                return ip;
            }
        }
    }
    return QStringLiteral("127.0.0.1");
}

QString StreamServer::baseUrl() const
{
    return QStringLiteral("http://%1:%2").arg(lanAddress()).arg(port());
}

QString StreamServer::trackUrl(qint64 id) const
{
    return baseUrl() + QStringLiteral("/media/%1").arg(id);
}

bool StreamServer::start(quint16 port)
{
    stop();
    http_ = new QTcpServer(this);
    if (!http_->listen(QHostAddress::Any, port)) {
        emit statusMessage(QStringLiteral("Media streaming could not listen on port %1.").arg(port));
        http_->deleteLater();
        http_ = nullptr;
        return false;
    }
    connect(http_, &QTcpServer::newConnection, this, &StreamServer::acceptConnection);
    ssdp_ = new QUdpSocket(this);
    if (ssdp_->bind(QHostAddress::AnyIPv4, 1900, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        ssdp_->joinMulticastGroup(QHostAddress(QLatin1String(kSsdpAddress)));
        connect(ssdp_, &QUdpSocket::readyRead, this, &StreamServer::onSsdp);
    }
    announce_ = new QTimer(this);
    connect(announce_, &QTimer::timeout, this, [this] { advertise(true); discoverRenderers(); });
    announce_->start(60000);
    advertise(true);
    discoverRenderers();
    emit statusMessage(QStringLiteral("Media streaming is on as %1 at %2.").arg(friendlyName_, baseUrl()));
    return true;
}

void StreamServer::stop()
{
    if (announce_) {
        advertise(false);
        announce_->stop();
        announce_->deleteLater();
        announce_ = nullptr;
    }
    if (ssdp_) {
        ssdp_->deleteLater();
        ssdp_ = nullptr;
    }
    if (http_) {
        http_->close();
        http_->deleteLater();
        http_ = nullptr;
    }
}

bool StreamServer::isRunning() const
{
    return http_ && http_->isListening();
}

quint16 StreamServer::port() const
{
    return http_ ? http_->serverPort() : 0;
}

void StreamServer::advertise(bool alive)
{
    if (!search_) {
        search_ = new QUdpSocket(this);
    }
    const QString location = baseUrl() + QStringLiteral("/description.xml");
    const QString server = QStringLiteral("Linux/UPnP/1.0 LMP/") + QStringLiteral(LMP_VERSION);
    const QStringList types = {
        QStringLiteral("upnp:rootdevice"),
        QStringLiteral("uuid:") + uuid_,
        QStringLiteral("urn:schemas-upnp-org:device:MediaServer:1"),
        QStringLiteral("urn:schemas-upnp-org:service:ContentDirectory:1"),
        QStringLiteral("urn:schemas-upnp-org:service:ConnectionManager:1")};
    for (const QString &type : types) {
        SsdpNotice notice;
        notice.location = location;
        notice.notificationType = type;
        notice.server = server;
        notice.uniqueServiceName = QStringLiteral("uuid:%1::%2").arg(uuid_, type);
        const QByteArray packet = alive ? ssdpAlive(notice) : ssdpByeBye(notice);
        search_->writeDatagram(packet, QHostAddress(QLatin1String(kSsdpAddress)), 1900);
    }
}

void StreamServer::onSsdp()
{
    while (ssdp_ && ssdp_->hasPendingDatagrams()) {
        const QNetworkDatagram datagram = ssdp_->receiveDatagram();
        const QString text = QString::fromUtf8(datagram.data());
        if (!text.startsWith(QLatin1String("M-SEARCH"), Qt::CaseInsensitive)) {
            continue;
        }
        const QString st = text.section(QStringLiteral("ST:"), 1).section('\n', 0, 0).trimmed();
        if (!(st == QLatin1String("ssdp:all") || st.contains(QLatin1String("MediaServer"))
              || st.contains(QLatin1String("ContentDirectory")) || st.contains(uuid_)
              || st == QLatin1String("upnp:rootdevice"))) {
            continue;
        }
        SsdpNotice notice;
        notice.location = baseUrl() + QStringLiteral("/description.xml");
        notice.notificationType = st == QLatin1String("ssdp:all")
            ? QStringLiteral("urn:schemas-upnp-org:device:MediaServer:1")
            : st;
        notice.server = QStringLiteral("Linux/UPnP/1.0 LMP/") + QStringLiteral(LMP_VERSION);
        notice.uniqueServiceName = QStringLiteral("uuid:%1::%2").arg(uuid_, notice.notificationType);
        if (search_) {
            search_->writeDatagram(ssdpSearchResponse(notice), datagram.senderAddress(), datagram.senderPort());
        }
    }
}

void StreamServer::acceptConnection()
{
    while (http_ && http_->hasPendingConnections()) {
        QTcpSocket *socket = http_->nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readSocket(socket); });
        connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
        auto *headerTimer = new QTimer(socket);
        headerTimer->setObjectName(QStringLiteral("headerTimeout"));
        headerTimer->setSingleShot(true);
        headerTimer->setInterval(15000);
        connect(headerTimer, &QTimer::timeout, socket, [socket] { socket->disconnectFromHost(); });
        headerTimer->start();
        if (socket->bytesAvailable() > 0) {
            readSocket(socket);
        }
    }
}

void StreamServer::readSocket(QTcpSocket *socket)
{
    if (!socket) {
        return;
    }
    auto *headerTimer = socket->findChild<QTimer *>(QStringLiteral("headerTimeout"));
    const QByteArray raw = socket->property("buffer").toByteArray() + socket->readAll();
    const HttpRequest request = parseHttpRequest(raw);
    if (!request.complete) {
        if (raw.size() > 1024 * 1024) {
            socket->disconnectFromHost();
            return;
        }
        socket->setProperty("buffer", raw);
        if (headerTimer) {
            headerTimer->start();
        }
        return;
    }
    if (headerTimer) {
        headerTimer->stop();
    }
    socket->setProperty("buffer", QByteArray());
    const DlnaHttpResult result = handleDlnaRequest(database_, request, socket->peerAddress().toString(), policy_,
                                                    friendlyName_, uuid_, baseUrl(), updateId_, picturesFolder_,
                                                    videosFolder_, videoSubfolders_);
    QByteArray header = QByteArray("HTTP/1.1 ") + QByteArray::number(result.status) + " ";
    if (result.status == 200) {
        header += "OK";
    } else if (result.status == 206) {
        header += "Partial Content";
    } else if (result.status == 403) {
        header += "Forbidden";
    } else if (result.status == 404) {
        header += "Not Found";
    } else if (result.status == 405) {
        header += "Method Not Allowed";
    } else if (result.status == 416) {
        header += "Range Not Satisfiable";
    } else {
        header += "Error";
    }
    header += "\r\nContent-Type: " + result.contentType + "\r\nAccept-Ranges: bytes\r\nConnection: close\r\n"
              "Access-Control-Allow-Origin: *\r\nAccess-Control-Expose-Headers: Content-Length, Content-Range, Accept-Ranges\r\n"
              "Access-Control-Allow-Methods: GET, HEAD, OPTIONS\r\nAccess-Control-Allow-Headers: Range\r\n";
    qint64 length = result.body.size();
    QFile *file = nullptr;
    if (!result.filePath.isEmpty()) {
        file = new QFile(result.filePath, socket);
        if (!file->open(QIODevice::ReadOnly) || !file->seek(result.offset)) {
            const QByteArray missing = "Not found";
            socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: " + QByteArray::number(missing.size())
                          + "\r\nConnection: close\r\n\r\n" + missing);
            socket->disconnectFromHost();
            return;
        }
        length = result.length;
        if (result.status == 206) {
            header += "Content-Range: bytes " + QByteArray::number(result.offset) + "-"
                + QByteArray::number(result.offset + result.length - 1) + "/" + QByteArray::number(file->size()) + "\r\n";
        }
    }
    header += "Content-Length: " + QByteArray::number(length) + "\r\n\r\n";
    socket->write(header);
    if (result.headOnly || !file) {
        if (!result.headOnly) socket->write(result.body);
        socket->disconnectFromHost();
        return;
    }
    auto pump = [socket, file, left = result.length]() mutable {
        if (socket->state() != QAbstractSocket::ConnectedState) return;
        while (left > 0 && socket->bytesToWrite() < 256 * 1024) {
            const QByteArray chunk = file->read(qMin<qint64>(left, 64 * 1024));
            if (chunk.isEmpty() || socket->write(chunk) < 0) {
                socket->disconnectFromHost();
                return;
            }
            left -= chunk.size();
        }
        if (!left) socket->disconnectFromHost();
    };
    // Kick off via the header's bytesWritten signal; later calls keep the socket buffer bounded.
    connect(socket, &QTcpSocket::bytesWritten, file, std::move(pump));
}

void StreamServer::registerRenderer(DlnaRenderer renderer)
{
    renderer.lastSeen = QDateTime::currentSecsSinceEpoch();
    for (auto &entry : renderers_) {
        if (entry.location == renderer.location && entry.protocol == renderer.protocol) {
            entry = renderer;
            return;
        }
    }
    renderers_.append(renderer);
    emit renderersChanged();
}

void StreamServer::discoverChromecasts()
{
    if (mdns_) return;
    mdns_ = new QProcess(this);
    auto *process = mdns_;
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        mdns_ = nullptr;
        process->deleteLater();
    });
    connect(process, &QProcess::finished, this, [this, process] {
        const auto lines = QString::fromUtf8(process->readAllStandardOutput()).split(QLatin1Char('\n'));
        for (const auto &line : lines) {
            const auto fields = line.split(QLatin1Char(';'));
            if (fields.size() < 9 || fields.at(0) != QLatin1String("=") || fields.at(2) != QLatin1String("IPv4")) continue;
            const QString address = fields.at(7);
            const auto port = fields.at(8).toUShort();
            if (!port || !streamAccessAllowed(address, policy_)) continue;
            const QRegularExpression capabilities(QStringLiteral("\\bca=(\\d+)"));
            const auto match = capabilities.match(fields.mid(9).join(QLatin1Char(';')));
            const int flags = match.hasMatch() ? match.captured(1).toInt() : 5;
            DlnaRenderer renderer;
            renderer.protocol = DlnaRenderer::Protocol::Chromecast;
            renderer.name = fields.at(3);
            renderer.name.replace(QStringLiteral("\\032"), QStringLiteral(" "));
            renderer.location = address;
            renderer.port = port;
            renderer.video = flags & 1;
            renderer.audio = flags & 4;
            if (renderer.audio || renderer.video) registerRenderer(renderer);
        }
        mdns_ = nullptr;
        process->deleteLater();
    });
    process->start(QStringLiteral("avahi-browse"), {QStringLiteral("-prt"), QStringLiteral("_googlecast._tcp")});
    QTimer::singleShot(8000, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
}

void StreamServer::discoverRenderers()
{
    const auto cutoff = QDateTime::currentSecsSinceEpoch() - 180;
    if (renderers_.removeIf([=](const DlnaRenderer &renderer) { return renderer.lastSeen < cutoff; }))
        emit renderersChanged();
    discoverChromecasts();
    if (!search_) search_ = new QUdpSocket(this);
    if (!search_->property("watching").toBool()) {
        search_->setProperty("watching", true);
        connect(search_, &QUdpSocket::readyRead, this, [this] {
            while (search_->hasPendingDatagrams()) {
                const auto datagram = search_->receiveDatagram();
                const QString peer = datagram.senderAddress().toString();
                if (!streamAccessAllowed(peer, policy_)) continue;
                const QString text = QString::fromUtf8(datagram.data());
                const bool roku = text.contains(QLatin1String("roku:ecp"), Qt::CaseInsensitive);
                if (!roku && !text.contains(QLatin1String("MediaRenderer"), Qt::CaseInsensitive)) continue;
                const QUrl url(text.section(QStringLiteral("LOCATION:"), 1, 1, QString::SectionCaseInsensitiveSeps)
                                   .section(QLatin1Char('\n'), 0, 0).trimmed());
                if (url.scheme() != QLatin1String("http") || QHostAddress(url.host()) != datagram.senderAddress()
                    || !url.userInfo().isEmpty()) continue;
                const QString location = url.toString();
                bool known = false;
                for (auto &renderer : renderers_) {
                    if (renderer.location != location) continue;
                    renderer.lastSeen = QDateTime::currentSecsSinceEpoch();
                    known = true;
                }
                if (known || pendingRenderers_.contains(location)) continue;
                if (!network_) network_ = new QNetworkAccessManager(this);
                QNetworkRequest request(roku ? url.resolved(QUrl(QStringLiteral("/query/apps"))) : url);
                request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
                request.setTransferTimeout(5000);
                auto *reply = network_->get(request);
                pendingRenderers_.insert(location);
                connect(reply, &QNetworkReply::finished, this, [this, reply, url, location, roku] {
                    reply->deleteLater();
                    pendingRenderers_.remove(location);
                    if (reply->error() != QNetworkReply::NoError) return;
                    QXmlStreamReader reader(reply->readAll());
                    QString name;
                    QString control;
                    bool inAv = false;
                    while (!reader.atEnd()) {
                        reader.readNext();
                        if (reader.isEndElement() && reader.name() == QLatin1String("service")) inAv = false;
                        if (!reader.isStartElement()) continue;
                        if (roku && reader.name() == QLatin1String("app")) {
                            const QString id = reader.attributes().value(QLatin1String("id")).toString();
                            if (reader.readElementText() == QLatin1String("Roku Media Player")
                                && QRegularExpression(QStringLiteral("^[0-9]+$")).match(id).hasMatch()) {
                                name = QStringLiteral("Roku Media Player (%1)").arg(url.host());
                                control = QStringLiteral("/launch/") + id;
                            }
                        } else if (reader.name() == QLatin1String("friendlyName") && name.isEmpty()) {
                            name = reader.readElementText().trimmed();
                        } else if (reader.name() == QLatin1String("serviceType")) {
                            inAv = reader.readElementText().trimmed() == QLatin1String("urn:schemas-upnp-org:service:AVTransport:1");
                        } else if (inAv && reader.name() == QLatin1String("controlURL")) {
                            control = reader.readElementText().trimmed();
                        }
                    }
                    const QUrl absolute = url.resolved(QUrl(control));
                    if (reader.hasError() || control.isEmpty() || absolute.host() != url.host()
                        || absolute.scheme() != url.scheme() || !absolute.userInfo().isEmpty()) return;
                    DlnaRenderer renderer;
                    renderer.name = name.isEmpty() ? QStringLiteral("DLNA renderer") : name;
                    renderer.location = location;
                    renderer.controlUrl = absolute.toString();
                    renderer.protocol = roku ? DlnaRenderer::Protocol::Roku : DlnaRenderer::Protocol::Dlna;
                    registerRenderer(renderer);
                });
            }
        });
    }
    for (const QByteArray &target : {QByteArray("urn:schemas-upnp-org:device:MediaRenderer:1"), QByteArray("roku:ecp")}) {
        const QByteArray request = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n"
            "MAN: \"ssdp:discover\"\r\nMX: 2\r\nST: " + target + "\r\n\r\n";
        search_->writeDatagram(request, QHostAddress(QLatin1String(kSsdpAddress)), 1900);
    }
}

QVector<DlnaRenderer> StreamServer::renderers() const
{
    return renderers_;
}

QString StreamServer::rendererBaseUrl(const DlnaRenderer &renderer) const
{
    const QString host = renderer.protocol == DlnaRenderer::Protocol::Chromecast
        ? renderer.location : QUrl(renderer.controlUrl).host();
    QUdpSocket route;
    route.connectToHost(host, 1900);
    const auto address = route.localAddress();
    if (!address.isNull() && !address.isLoopback())
        return QStringLiteral("http://%1:%2").arg(address.toString()).arg(port());
    return baseUrl();
}

void StreamServer::playTo(const DlnaRenderer &renderer, qint64 trackId)
{
    if (!isRunning()) {
        emit statusMessage(QStringLiteral("Turn on media streaming before using Play To."));
        return;
    }
    const TrackRecord track = database_ ? database_->track(trackId) : TrackRecord{};
    if (track.id <= 0) {
        emit statusMessage(QStringLiteral("Play To needs a song from the library."));
        return;
    }
    dispatchCast(renderer, trackObject(track, QStringLiteral("music"), rendererBaseUrl(renderer)));
}

void StreamServer::playVideoTo(const DlnaRenderer &renderer, const QString &path)
{
    if (!isRunning() || !isVideoPath(path) || !mediaFileAllowed(path, {}, videosFolder_, videoSubfolders_)) {
        emit statusMessage(QStringLiteral("Select a video in the shared Videos library."));
        return;
    }
    dispatchCast(renderer, fileObject(path, QStringLiteral("videos"), rendererBaseUrl(renderer), false));
}

void StreamServer::dispatchCast(const DlnaRenderer &renderer, const DlnaObject &object)
{
    const bool video = object.upnpClass == QLatin1String("object.item.videoItem");
    if ((video && !renderer.video) || (!video && !renderer.audio)) {
        emit statusMessage(QStringLiteral("%1 does not advertise this media type.").arg(renderer.name));
        return;
    }
    if (renderer.protocol == DlnaRenderer::Protocol::Chromecast) {
        if (!streamAccessAllowed(renderer.location, policy_)) return;
        auto *session = new CastSession(renderer.location, renderer.port, object, http_);
        connect(session, &CastSession::statusChanged, this, [this, renderer](bool playing, const QString &detail) {
            emit statusMessage(playing ? QStringLiteral("Playing to %1.").arg(renderer.name)
                                       : QStringLiteral("%1: %2").arg(renderer.name, detail));
        });
        return;
    }
    const QByteArray metadata = dlnaDidl({object}).toUtf8();
    if (!network_) {
        network_ = new QNetworkAccessManager(this);
    }
    QNetworkRequest request{QUrl(renderer.controlUrl)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(8000);
    if (!streamAccessAllowed(request.url().host(), policy_)) return;
    if (renderer.protocol == DlnaRenderer::Protocol::Roku) {
        auto *reply = network_->post(request, QByteArray());
        connect(reply, &QNetworkReply::finished, this, [this, reply, renderer] {
            reply->deleteLater();
            emit statusMessage(reply->error() == QNetworkReply::NoError
                ? QStringLiteral("Opened %1. Choose LMP and select media on the Roku.").arg(renderer.name)
                : QStringLiteral("The Roku refused network app launch.").arg(renderer.name));
        });
        return;
    }
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("text/xml; charset=\"utf-8\""));
    request.setRawHeader("SOAPAction", "\"urn:schemas-upnp-org:service:AVTransport:1#SetAVTransportURI\"");
    QNetworkReply *reply = network_->post(request, dlnaSetAvTransportUri(object.resourceUrl, QString::fromUtf8(metadata)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, renderer] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit statusMessage(QStringLiteral("Play To could not reach %1.").arg(renderer.name));
            return;
        }
        QNetworkRequest play{QUrl(renderer.controlUrl)};
        play.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        play.setTransferTimeout(8000);
        play.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("text/xml; charset=\"utf-8\""));
        play.setRawHeader("SOAPAction", "\"urn:schemas-upnp-org:service:AVTransport:1#Play\"");
        QNetworkReply *playReply = network_->post(play, dlnaPlayEnvelope());
        connect(playReply, &QNetworkReply::finished, this, [this, playReply, renderer] {
            playReply->deleteLater();
            emit statusMessage(playReply->error() == QNetworkReply::NoError
                                   ? QStringLiteral("Playing to %1.").arg(renderer.name)
                                   : QStringLiteral("Play To was refused by %1.").arg(renderer.name));
        });
    });
}

} // namespace lmp
