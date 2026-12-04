// SPDX-License-Identifier: GPL-3.0-or-later

#include "StreamServer.h"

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
                                "http-get:*:audio/mp4:*,http-get:*:audio/wav:*,http-get:*:audio/x-ms-wma:*")},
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
    friendlyName_ = name.trimmed().isEmpty() ? QStringLiteral("Linux Media Player") : name.trimmed();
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
    connect(announce_, &QTimer::timeout, this, [this] { advertise(true); });
    announce_->start(60000);
    advertise(true);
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
    const QByteArray raw = socket->property("buffer").toByteArray() + socket->readAll();
    const HttpRequest request = parseHttpRequest(raw);
    if (!request.complete) {
        if (raw.size() > 1024 * 1024) {
            socket->disconnectFromHost();
            return;
        }
        socket->setProperty("buffer", raw);
        return;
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
    header += "\r\nContent-Type: " + result.contentType + "\r\nAccept-Ranges: bytes\r\nConnection: close\r\n";
    qint64 length = result.body.size();
    QFile file;
    if (!result.filePath.isEmpty()) {
        file.setFileName(result.filePath);
        if (!file.open(QIODevice::ReadOnly)) {
            const QByteArray missing = "Not found";
            socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: " + QByteArray::number(missing.size())
                          + "\r\nConnection: close\r\n\r\n" + missing);
            socket->disconnectFromHost();
            return;
        }
        length = result.length;
        if (result.status == 206) {
            header += "Content-Range: bytes " + QByteArray::number(result.offset) + "-"
                + QByteArray::number(result.offset + result.length - 1) + "/" + QByteArray::number(file.size()) + "\r\n";
        }
    }
    header += "Content-Length: " + QByteArray::number(length) + "\r\n\r\n";
    socket->write(header);
    if (!result.headOnly) {
        if (file.isOpen()) {
            file.seek(result.offset);
            qint64 left = result.length;
            while (left > 0) {
                const QByteArray chunk = file.read(qMin<qint64>(left, 64 * 1024));
                if (chunk.isEmpty()) {
                    break;
                }
                socket->write(chunk);
                left -= chunk.size();
            }
        } else {
            socket->write(result.body);
        }
    }
    socket->disconnectFromHost();
}

void StreamServer::discoverRenderers()
{
    if (!search_) {
        search_ = new QUdpSocket(this);
        search_->bind(QHostAddress::AnyIPv4, 0, QUdpSocket::ShareAddress);
    }
    const QByteArray search =
        "M-SEARCH * HTTP/1.1\r\n"
        "HOST: 239.255.255.250:1900\r\n"
        "MAN: \"ssdp:discover\"\r\n"
        "MX: 2\r\n"
        "ST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n";
    search_->writeDatagram(search, QHostAddress(QLatin1String(kSsdpAddress)), 1900);
    if (!search_->property("watching").toBool()) {
        search_->setProperty("watching", true);
        connect(search_, &QUdpSocket::readyRead, this, [this] {
        while (search_->hasPendingDatagrams()) {
            const QNetworkDatagram datagram = search_->receiveDatagram();
            const QString text = QString::fromUtf8(datagram.data());
            if (!text.contains(QLatin1String("MediaRenderer"), Qt::CaseInsensitive)) {
                continue;
            }
            const QString location = text.section(QStringLiteral("LOCATION:"), 1, 1, QString::SectionCaseInsensitiveSeps)
                                         .section('\n', 0, 0)
                                         .trimmed();
            if (location.isEmpty()) {
                continue;
            }
            bool known = false;
            for (const DlnaRenderer &renderer : renderers_) {
                known = known || renderer.location == location;
            }
            if (known) {
                continue;
            }
            if (!network_) {
                network_ = new QNetworkAccessManager(this);
            }
            QNetworkReply *reply = network_->get(QNetworkRequest(QUrl(location)));
            connect(reply, &QNetworkReply::finished, this, [this, reply, location] {
                const QByteArray xml = reply->readAll();
                reply->deleteLater();
                QString name = QStringLiteral("DLNA renderer");
                QString control;
                QXmlStreamReader reader(xml);
                bool inAv = false;
                while (!reader.atEnd()) {
                    reader.readNext();
                    if (!reader.isStartElement()) {
                        if (reader.isEndElement() && reader.name() == QLatin1String("service")) {
                            inAv = false;
                        }
                        continue;
                    }
                    if (reader.name() == QLatin1String("friendlyName") && name == QLatin1String("DLNA renderer")) {
                        name = reader.readElementText().trimmed();
                    } else if (reader.name() == QLatin1String("serviceType")
                               && reader.readElementText().contains(QLatin1String("AVTransport"))) {
                        inAv = true;
                    } else if (inAv && reader.name() == QLatin1String("controlURL")) {
                        control = reader.readElementText().trimmed();
                    }
                }
                if (control.isEmpty()) {
                    return;
                }
                const QUrl absolute = QUrl(location).resolved(QUrl(control));
                DlnaRenderer renderer;
                renderer.name = name;
                renderer.location = location;
                renderer.controlUrl = absolute.toString();
                renderers_.append(renderer);
                emit renderersChanged();
                emit statusMessage(QStringLiteral("Play To found %1.").arg(name));
            });
        }
        });
    }
}

QVector<DlnaRenderer> StreamServer::renderers() const
{
    return renderers_;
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
    DlnaObject object = trackObject(track, QStringLiteral("music"), baseUrl());
    const QByteArray metadata = dlnaDidl({object}).toUtf8();
    if (!network_) {
        network_ = new QNetworkAccessManager(this);
    }
    QNetworkRequest request{QUrl(renderer.controlUrl)};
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
