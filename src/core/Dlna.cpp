// SPDX-License-Identifier: GPL-3.0-or-later

#include "Dlna.h"

#include <QUrl>
#include <QXmlStreamReader>

namespace lmp {
namespace {

bool ipv4Local(const QStringList &parts)
{
    if (parts.size() != 4) {
        return false;
    }
    int octets[4];
    for (int i = 0; i < 4; ++i) {
        bool ok = false;
        octets[i] = parts.at(i).toInt(&ok);
        if (!ok || octets[i] < 0 || octets[i] > 255) {
            return false;
        }
    }
    if (octets[0] == 10 || octets[0] == 127) {
        return true;
    }
    if (octets[0] == 192 && octets[1] == 168) {
        return true;
    }
    if (octets[0] == 169 && octets[1] == 254) {
        return true;
    }
    if (octets[0] == 172 && octets[1] >= 16 && octets[1] <= 31) {
        return true;
    }
    return false;
}

QString headerValue(const QString &header)
{
    QString text = header.trimmed();
    if (text.startsWith(QLatin1Char('"')) && text.endsWith(QLatin1Char('"'))) {
        text = text.mid(1, text.size() - 2);
    }
    const int hash = text.indexOf(QLatin1Char('#'));
    const QString action = hash >= 0 ? text.mid(hash + 1) : text;
    const int colon = action.lastIndexOf(QLatin1Char(':'));
    QString name = colon >= 0 ? action.mid(colon + 1) : action;
    name = name.trimmed();
    name.remove(QLatin1Char('"'));
    return name.trimmed();
}

QString tagText(const QByteArray &body, const QString &name)
{
    QXmlStreamReader xml(body);
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name().compare(name, Qt::CaseInsensitive) == 0) {
            return xml.readElementText().trimmed();
        }
    }
    return {};
}

} // namespace

bool isLocalNetworkAddress(const QString &ip)
{
    QString text = ip.trimmed().toLower();
    if (text.startsWith(QLatin1String("::ffff:"))) {
        text = text.mid(7);
    }
    if (text.isEmpty()) {
        return false;
    }
    if (text == QLatin1String("::1") || text.startsWith(QLatin1String("fe80:"))
        || text.startsWith(QLatin1String("fc")) || text.startsWith(QLatin1String("fd"))) {
        return true;
    }
    const int zone = text.indexOf(QLatin1Char('%'));
    const QString bare = zone >= 0 ? text.left(zone) : text;
    if (bare.contains(QLatin1Char(':'))) {
        return bare.startsWith(QLatin1String("fe80:")) || bare.startsWith(QLatin1String("fc"))
            || bare.startsWith(QLatin1String("fd")) || bare == QLatin1String("::1");
    }
    return ipv4Local(bare.split(QLatin1Char('.')));
}

bool streamAccessAllowed(const QString &ip, const StreamPolicy &policy)
{
    const QString text = ip.trimmed();
    for (const QString &denied : policy.denied) {
        if (denied.compare(text, Qt::CaseInsensitive) == 0) {
            return false;
        }
    }
    for (const QString &allowed : policy.allowed) {
        if (allowed.compare(text, Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return policy.allowAllLocal && isLocalNetworkAddress(text);
}

QString dlnaXmlEscape(const QString &text)
{
    QString escaped;
    escaped.reserve(text.size());
    for (const QChar ch : text) {
        switch (ch.unicode()) {
        case '&':
            escaped += QStringLiteral("&amp;");
            break;
        case '<':
            escaped += QStringLiteral("&lt;");
            break;
        case '>':
            escaped += QStringLiteral("&gt;");
            break;
        case '"':
            escaped += QStringLiteral("&quot;");
            break;
        default:
            escaped += ch;
            break;
        }
    }
    return escaped;
}

QString dlnaMimeForExtension(const QString &extension)
{
    const QString ext = extension.toLower();
    if (ext == QLatin1String("mp3")) {
        return QStringLiteral("audio/mpeg");
    }
    if (ext == QLatin1String("flac")) {
        return QStringLiteral("audio/flac");
    }
    if (ext == QLatin1String("ogg") || ext == QLatin1String("oga") || ext == QLatin1String("opus")) {
        return QStringLiteral("audio/ogg");
    }
    if (ext == QLatin1String("m4a") || ext == QLatin1String("mp4") || ext == QLatin1String("aac")) {
        return QStringLiteral("audio/mp4");
    }
    if (ext == QLatin1String("wma") || ext == QLatin1String("asf")) {
        return QStringLiteral("audio/x-ms-wma");
    }
    if (ext == QLatin1String("wav")) {
        return QStringLiteral("audio/wav");
    }
    if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg")) {
        return QStringLiteral("image/jpeg");
    }
    if (ext == QLatin1String("png")) {
        return QStringLiteral("image/png");
    }
    return QStringLiteral("application/octet-stream");
}

QString dlnaDuration(qint64 durationMs)
{
    if (durationMs <= 0) {
        return {};
    }
    const qint64 total = durationMs / 1000;
    return QStringLiteral("%1:%2:%3.000")
        .arg(total / 3600)
        .arg((total / 60) % 60, 2, 10, QChar('0'))
        .arg(total % 60, 2, 10, QChar('0'));
}

QString dlnaDidl(const QList<DlnaObject> &objects)
{
    QString xml;
    xml += QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\""
        " xmlns:dc=\"http://purl.org/dc/elements/1.1/\""
        " xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\">");
    for (const DlnaObject &object : objects) {
        const QString tag = object.container ? QStringLiteral("container") : QStringLiteral("item");
        xml += QStringLiteral("<%1 id=\"%2\" parentID=\"%3\" restricted=\"1\"")
                   .arg(tag, dlnaXmlEscape(object.id), dlnaXmlEscape(object.parentId));
        if (object.container) {
            xml += QStringLiteral(" childCount=\"%1\"").arg(object.childCount);
        }
        xml += QStringLiteral("><dc:title>%1</dc:title><upnp:class>%2</upnp:class>")
                   .arg(dlnaXmlEscape(object.title),
                        object.container ? QStringLiteral("object.container")
                                         : (object.upnpClass.isEmpty() ? QStringLiteral("object.item.audioItem.musicTrack")
                                                                       : object.upnpClass));
        if (!object.artist.isEmpty()) {
            xml += QStringLiteral("<upnp:artist>%1</upnp:artist>").arg(dlnaXmlEscape(object.artist));
        }
        if (!object.album.isEmpty()) {
            xml += QStringLiteral("<upnp:album>%1</upnp:album>").arg(dlnaXmlEscape(object.album));
        }
        if (!object.genre.isEmpty()) {
            xml += QStringLiteral("<upnp:genre>%1</upnp:genre>").arg(dlnaXmlEscape(object.genre));
        }
        if (!object.artUrl.isEmpty()) {
            xml += QStringLiteral("<upnp:albumArtURI>%1</upnp:albumArtURI>").arg(dlnaXmlEscape(object.artUrl));
        }
        if (!object.resourceUrl.isEmpty()) {
            xml += QStringLiteral("<res protocolInfo=\"http-get:*:%1:*\"").arg(dlnaXmlEscape(object.mime));
            if (object.sizeBytes > 0) {
                xml += QStringLiteral(" size=\"%1\"").arg(object.sizeBytes);
            }
            const QString duration = dlnaDuration(object.durationMs);
            if (!duration.isEmpty()) {
                xml += QStringLiteral(" duration=\"%1\"").arg(duration);
            }
            xml += QStringLiteral(">%1</res>").arg(dlnaXmlEscape(object.resourceUrl));
        }
        xml += QStringLiteral("</%1>").arg(tag);
    }
    xml += QStringLiteral("</DIDL-Lite>");
    return xml;
}

bool dlnaActionIsReadOnly(const QString &action)
{
    const QString name = action.trimmed();
    return name == QLatin1String("Browse") || name == QLatin1String("GetSearchCapabilities")
        || name == QLatin1String("GetSortCapabilities") || name == QLatin1String("GetSystemUpdateID")
        || name == QLatin1String("GetProtocolInfo") || name == QLatin1String("GetCurrentConnectionIDs")
        || name == QLatin1String("GetCurrentConnectionInfo") || name == QLatin1String("Search");
}

SoapRequest parseDlnaSoap(const QByteArray &body, const QString &soapActionHeader)
{
    SoapRequest request;
    request.action = headerValue(soapActionHeader);
    if (request.action.isEmpty()) {
        request.action = headerValue(tagText(body, QStringLiteral("Body")));
        QXmlStreamReader xml(body);
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement()) {
                continue;
            }
            const QString name = xml.name().toString();
            if (name.endsWith(QLatin1String("Response")) || name == QLatin1String("Envelope")
                || name == QLatin1String("Body") || name == QLatin1String("Header")) {
                continue;
            }
            if (dlnaActionIsReadOnly(name) || name.contains(QLatin1String("Object"))
                || name.contains(QLatin1String("Resource")) || name.contains(QLatin1String("Import"))
                || name.contains(QLatin1String("Delete")) || name.contains(QLatin1String("Update"))
                || name.contains(QLatin1String("Create"))) {
                request.action = name;
                break;
            }
        }
    }
    request.readOnly = dlnaActionIsReadOnly(request.action);
    request.objectId = tagText(body, QStringLiteral("ObjectID"));
    if (request.objectId.isEmpty()) {
        request.objectId = QStringLiteral("0");
    }
    const QString flag = tagText(body, QStringLiteral("BrowseFlag"));
    if (!flag.isEmpty()) {
        request.browseFlag = flag;
    }
    request.startIndex = tagText(body, QStringLiteral("StartingIndex")).toInt();
    request.requestedCount = tagText(body, QStringLiteral("RequestedCount")).toInt();
    if (request.startIndex < 0) {
        request.startIndex = 0;
    }
    return request;
}

QByteArray dlnaSoapFault(int code, const QString &description)
{
    const QString xml = QStringLiteral(
                            "<?xml version=\"1.0\"?>"
                            "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\">"
                            "<s:Body><s:Fault><faultcode>s:Client</faultcode>"
                            "<faultstring>UPnPError</faultstring><detail>"
                            "<UPnPError xmlns=\"urn:schemas-upnp-org:control-1-0\">"
                            "<errorCode>%1</errorCode><errorDescription>%2</errorDescription>"
                            "</UPnPError></detail></s:Fault></s:Body></s:Envelope>")
                            .arg(code)
                            .arg(dlnaXmlEscape(description));
    return xml.toUtf8();
}

QByteArray dlnaBrowseResponse(const QString &didl, int returned, int total, int updateId)
{
    const QString xml = QStringLiteral(
                            "<?xml version=\"1.0\"?>"
                            "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\""
                            " s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
                            "<s:Body><u:BrowseResponse xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\">"
                            "<Result>%1</Result><NumberReturned>%2</NumberReturned>"
                            "<TotalMatches>%3</TotalMatches><UpdateID>%4</UpdateID>"
                            "</u:BrowseResponse></s:Body></s:Envelope>")
                            .arg(dlnaXmlEscape(didl))
                            .arg(returned)
                            .arg(total)
                            .arg(updateId);
    return xml.toUtf8();
}

QByteArray dlnaSimpleResponse(const QString &action, const QList<QPair<QString, QString>> &fields, const QString &service)
{
    QString body;
    for (const auto &field : fields) {
        body += QStringLiteral("<%1>%2</%1>").arg(field.first, dlnaXmlEscape(field.second));
    }
    const QString xml = QStringLiteral(
                            "<?xml version=\"1.0\"?>"
                            "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\""
                            " s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
                            "<s:Body><u:%1Response xmlns:u=\"%3\">"
                            "%2</u:%1Response></s:Body></s:Envelope>")
                            .arg(action, body, service);
    return xml.toUtf8();
}

QByteArray dlnaDeviceDescription(const QString &friendlyName, const QString &uuid, const QString &baseUrl)
{
    const QString xml = QStringLiteral(
                            "<?xml version=\"1.0\"?>"
                            "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
                            "<specVersion><major>1</major><minor>0</minor></specVersion>"
                            "<device><deviceType>urn:schemas-upnp-org:device:MediaServer:1</deviceType>"
                            "<friendlyName>%1</friendlyName><manufacturer>Zwiegnet</manufacturer>"
                            "<manufacturerURL>https://zwiegnet.com</manufacturerURL>"
                            "<modelName>Linux Media Player</modelName>"
                            "<modelNumber>%2</modelNumber>"
                            "<UDN>uuid:%3</UDN>"
                            "<serviceList>"
                            "<service><serviceType>urn:schemas-upnp-org:service:ContentDirectory:1</serviceType>"
                            "<serviceId>urn:upnp-org:serviceId:ContentDirectory</serviceId>"
                            "<SCPDURL>/scpd/contentdirectory.xml</SCPDURL>"
                            "<controlURL>/control/contentdirectory</controlURL>"
                            "<eventSubURL>/event/contentdirectory</eventSubURL></service>"
                            "<service><serviceType>urn:schemas-upnp-org:service:ConnectionManager:1</serviceType>"
                            "<serviceId>urn:upnp-org:serviceId:ConnectionManager</serviceId>"
                            "<SCPDURL>/scpd/connectionmanager.xml</SCPDURL>"
                            "<controlURL>/control/connectionmanager</controlURL>"
                            "<eventSubURL>/event/connectionmanager</eventSubURL></service>"
                            "</serviceList></device></root>")
                            .arg(dlnaXmlEscape(friendlyName), QStringLiteral(LMP_VERSION), dlnaXmlEscape(uuid));
    Q_UNUSED(baseUrl);
    return xml.toUtf8();
}

QByteArray dlnaContentDirectoryScpd()
{
    return QByteArray(
        "<?xml version=\"1.0\"?>"
        "<scpd xmlns=\"urn:schemas-upnp-org:service-1-0\"><specVersion><major>1</major><minor>0</minor></specVersion>"
        "<actionList>"
        "<action><name>Browse</name></action>"
        "<action><name>GetSearchCapabilities</name></action>"
        "<action><name>GetSortCapabilities</name></action>"
        "<action><name>GetSystemUpdateID</name></action>"
        "</actionList></scpd>");
}

QByteArray dlnaConnectionManagerScpd()
{
    return QByteArray(
        "<?xml version=\"1.0\"?>"
        "<scpd xmlns=\"urn:schemas-upnp-org:service-1-0\"><specVersion><major>1</major><minor>0</minor></specVersion>"
        "<actionList><action><name>GetProtocolInfo</name></action>"
        "<action><name>GetCurrentConnectionIDs</name></action>"
        "<action><name>GetCurrentConnectionInfo</name></action></actionList></scpd>");
}

QByteArray dlnaSetAvTransportUri(const QString &uri, const QString &metadata)
{
    const QString xml = QStringLiteral(
                            "<?xml version=\"1.0\"?>"
                            "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\""
                            " s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
                            "<s:Body><u:SetAVTransportURI xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">"
                            "<InstanceID>0</InstanceID><CurrentURI>%1</CurrentURI>"
                            "<CurrentURIMetaData>%2</CurrentURIMetaData></u:SetAVTransportURI></s:Body></s:Envelope>")
                            .arg(dlnaXmlEscape(uri), dlnaXmlEscape(metadata));
    return xml.toUtf8();
}

QByteArray dlnaPlayEnvelope()
{
    return QByteArray(
        "<?xml version=\"1.0\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\""
        " s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
        "<s:Body><u:Play xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">"
        "<InstanceID>0</InstanceID><Speed>1</Speed></u:Play></s:Body></s:Envelope>");
}

HttpRequest parseHttpRequest(const QByteArray &raw)
{
    HttpRequest request;
    const int split = raw.indexOf("\r\n\r\n");
    if (split < 0) {
        return request;
    }
    const QList<QByteArray> lines = raw.left(split).split('\n');
    if (lines.isEmpty()) {
        return request;
    }
    const QList<QByteArray> parts = lines.first().trimmed().split(' ');
    if (parts.size() < 2) {
        return request;
    }
    request.method = QString::fromLatin1(parts.at(0)).toUpper();
    request.target = QString::fromLatin1(parts.at(1));
    request.path = QUrl(request.target).path();
    if (request.path.isEmpty()) {
        request.path = request.target;
    }
    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        const int colon = line.indexOf(':');
        if (colon <= 0) {
            continue;
        }
        request.headers.append({QString::fromLatin1(line.left(colon)).trimmed().toLower(),
                                 QString::fromLatin1(line.mid(colon + 1)).trimmed()});
    }
    const QString length = httpHeader(request, QStringLiteral("content-length"));
    const int bodyBytes = length.toInt();
    if (bodyBytes < 0 || split + 4 + bodyBytes > raw.size()) {
        return request;
    }
    request.body = raw.mid(split + 4, bodyBytes);
    request.complete = true;
    return request;
}

QString httpHeader(const HttpRequest &request, const QString &name)
{
    const QString key = name.toLower();
    for (const auto &header : request.headers) {
        if (header.first == key) {
            return header.second;
        }
    }
    return {};
}

ByteRange parseByteRange(const QString &header, qint64 size)
{
    ByteRange range;
    if (!header.startsWith(QLatin1String("bytes="), Qt::CaseInsensitive) || size < 0) {
        return range;
    }
    const QString spec = header.mid(6).section(',', 0, 0).trimmed();
    const int dash = spec.indexOf('-');
    if (dash < 0) {
        return range;
    }
    range.present = true;
    bool okStart = false;
    bool okEnd = false;
    const QString startText = spec.left(dash);
    const QString endText = spec.mid(dash + 1);
    if (startText.isEmpty()) {
        // RFC 7233 suffix range: bytes=-N is the last N bytes, not bytes 0-N.
        const qint64 suffix = endText.toLongLong(&okEnd);
        if (endText.isEmpty() || !okEnd || suffix <= 0 || size <= 0) {
            range.present = false;
            return range;
        }
        range.start = suffix < size ? size - suffix : 0;
        range.end = size - 1;
        return range;
    }
    range.start = startText.toLongLong(&okStart);
    range.end = endText.isEmpty() ? size - 1 : endText.toLongLong(&okEnd);
    if (!okStart) {
        range.present = false;
    }
    if (!endText.isEmpty() && !okEnd) {
        range.present = false;
    }
    if (range.start < 0) {
        range.start = 0;
    }
    if (range.end < 0 || range.end >= size) {
        range.end = size - 1;
    }
    if (size <= 0 || range.start >= size || range.end < range.start) {
        range.present = false;
    }
    return range;
}

QByteArray ssdpAlive(const SsdpNotice &notice)
{
    return QStringLiteral(
               "NOTIFY * HTTP/1.1\r\n"
               "HOST: 239.255.255.250:1900\r\n"
               "CACHE-CONTROL: max-age=1800\r\n"
               "LOCATION: %1\r\n"
               "NT: %2\r\n"
               "NTS: ssdp:alive\r\n"
               "SERVER: %3\r\n"
               "USN: %4\r\n\r\n")
        .arg(notice.location, notice.notificationType, notice.server, notice.uniqueServiceName)
        .toUtf8();
}

QByteArray ssdpByeBye(const SsdpNotice &notice)
{
    return QStringLiteral(
               "NOTIFY * HTTP/1.1\r\n"
               "HOST: 239.255.255.250:1900\r\n"
               "NT: %1\r\n"
               "NTS: ssdp:byebye\r\n"
               "USN: %2\r\n\r\n")
        .arg(notice.notificationType, notice.uniqueServiceName)
        .toUtf8();
}

QByteArray ssdpSearchResponse(const SsdpNotice &notice)
{
    return QStringLiteral(
               "HTTP/1.1 200 OK\r\n"
               "CACHE-CONTROL: max-age=1800\r\n"
               "LOCATION: %1\r\n"
               "ST: %2\r\n"
               "SERVER: %3\r\n"
               "USN: %4\r\n\r\n")
        .arg(notice.location, notice.notificationType, notice.server, notice.uniqueServiceName)
        .toUtf8();
}

} // namespace lmp
