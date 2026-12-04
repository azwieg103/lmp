// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace lmp {

// Who may open the media server. Allow-all-local is the Windows Media Player
// style default: every address on the home network, nobody on the public internet.
struct StreamPolicy {
    bool allowAllLocal = true;
    QStringList allowed;
    QStringList denied;
};

bool isLocalNetworkAddress(const QString &ip);
bool streamAccessAllowed(const QString &ip, const StreamPolicy &policy);

QString dlnaXmlEscape(const QString &text);
QString dlnaMimeForExtension(const QString &extension);
QString dlnaDuration(qint64 durationMs);

struct DlnaObject {
    QString id;
    QString parentId;
    QString title;
    bool container = false;
    int childCount = 0;
    QString artist;
    QString album;
    QString genre;
    QString resourceUrl;
    QString artUrl;
    QString mime;
    QString upnpClass;
    qint64 sizeBytes = 0;
    qint64 durationMs = 0;
};

QString dlnaDidl(const QList<DlnaObject> &objects);

struct SoapRequest {
    QString action;
    QString objectId = QStringLiteral("0");
    QString browseFlag = QStringLiteral("BrowseDirectChildren");
    int startIndex = 0;
    int requestedCount = 0;
    bool readOnly = false;
};

// Read-only ContentDirectory and ConnectionManager actions. Anything that
// would create, delete, or import media is rejected.
bool dlnaActionIsReadOnly(const QString &action);
SoapRequest parseDlnaSoap(const QByteArray &body, const QString &soapActionHeader);

QByteArray dlnaSoapFault(int code, const QString &description);
QByteArray dlnaBrowseResponse(const QString &didl, int returned, int total, int updateId);
QByteArray dlnaSimpleResponse(const QString &action, const QList<QPair<QString, QString>> &fields,
                               const QString &service = QStringLiteral("urn:schemas-upnp-org:service:ContentDirectory:1"));
QByteArray dlnaDeviceDescription(const QString &friendlyName, const QString &uuid, const QString &baseUrl);
QByteArray dlnaContentDirectoryScpd();
QByteArray dlnaConnectionManagerScpd();

QByteArray dlnaSetAvTransportUri(const QString &uri, const QString &metadata);
QByteArray dlnaPlayEnvelope();

struct HttpRequest {
    QString method;
    QString target;
    QString path;
    QList<QPair<QString, QString>> headers;
    QByteArray body;
    bool complete = false;
};

HttpRequest parseHttpRequest(const QByteArray &raw);
QString httpHeader(const HttpRequest &request, const QString &name);

struct ByteRange {
    bool present = false;
    qint64 start = 0;
    qint64 end = -1;
};

ByteRange parseByteRange(const QString &header, qint64 size);

struct SsdpNotice {
    QString location;
    QString notificationType;
    QString uniqueServiceName;
    QString server;
};

QByteArray ssdpAlive(const SsdpNotice &notice);
QByteArray ssdpByeBye(const SsdpNotice &notice);
QByteArray ssdpSearchResponse(const SsdpNotice &notice);

} // namespace lmp
