// SPDX-License-Identifier: GPL-3.0-or-later
#include "CastSession.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QtEndian>

namespace lmp {
namespace {

const QString connection = QStringLiteral("urn:x-cast:com.google.cast.tp.connection");
const QString heartbeat = QStringLiteral("urn:x-cast:com.google.cast.tp.heartbeat");
const QString receiver = QStringLiteral("urn:x-cast:com.google.cast.receiver");
const QString media = QStringLiteral("urn:x-cast:com.google.cast.media");
const QString receiverId = QStringLiteral("receiver-0");
const QString appId = QStringLiteral("CC1AD845");

void appendVarint(QByteArray &bytes, quint64 value)
{
    while (value >= 128) {
        bytes.append(char((value & 127) | 128));
        value >>= 7;
    }
    bytes.append(char(value));
}

void appendField(QByteArray &bytes, int field, const QByteArray &value)
{
    appendVarint(bytes, (field << 3) | 2);
    appendVarint(bytes, value.size());
    bytes.append(value);
}

bool readVarint(QByteArrayView bytes, qsizetype &offset, quint64 &value)
{
    value = 0;
    for (int shift = 0; shift < 64 && offset < bytes.size(); shift += 7) {
        const auto byte = quint8(bytes.at(offset++));
        if (shift == 63 && byte > 1) return false;
        value |= quint64(byte & 127) << shift;
        if (!(byte & 128)) return true;
    }
    return false;
}

} // namespace

CastSession::CastSession(const QString &address, quint16 port, const DlnaObject &object, QObject *parent)
    : QObject(parent), object_(object)
{
    connect(&socket_, &QSslSocket::sslErrors, this, [this](const QList<QSslError> &errors) {
        // Receivers present device certificates rather than public HTTPS certificates.
        for (const auto &error : errors) {
            switch (error.error()) {
            case QSslError::SelfSignedCertificate:
            case QSslError::SelfSignedCertificateInChain:
            case QSslError::UnableToGetLocalIssuerCertificate:
            case QSslError::UnableToVerifyFirstCertificate:
            case QSslError::HostNameMismatch:
            case QSslError::CertificateUntrusted:
                break;
            default:
                return;
            }
        }
        socket_.ignoreSslErrors(errors);
    });
    connect(&socket_, &QSslSocket::encrypted, this, [this] {
        send(receiverId, connection, {{QStringLiteral("type"), QStringLiteral("CONNECT")}});
        send(receiverId, receiver, {{QStringLiteral("type"), QStringLiteral("LAUNCH")},
                                    {QStringLiteral("appId"), appId}, {QStringLiteral("requestId"), 1}});
    });
    connect(&socket_, &QSslSocket::readyRead, this, &CastSession::readMessages);
    connect(&socket_, &QSslSocket::errorOccurred, this, [this] { fail(socket_.errorString()); });
    connect(&socket_, &QSslSocket::disconnected, this, &QObject::deleteLater);
    auto *pulse = new QTimer(this);
    connect(pulse, &QTimer::timeout, this, [this] {
        if (socket_.isEncrypted()) send(receiverId, heartbeat, {{QStringLiteral("type"), QStringLiteral("PING")}});
    });
    pulse->start(5000);
    QTimer::singleShot(15000, this, [this] {
        if (!finished_) fail(QStringLiteral("The receiver did not confirm playback."));
    });
    socket_.connectToHostEncrypted(address, port);
}

void CastSession::send(const QString &target, const QString &nameSpace, const QJsonObject &payload)
{
    QByteArray message;
    appendVarint(message, 8);
    appendVarint(message, 0);
    appendField(message, 2, "sender-0");
    appendField(message, 3, target.toUtf8());
    appendField(message, 4, nameSpace.toUtf8());
    appendVarint(message, 40);
    appendVarint(message, 0);
    appendField(message, 6, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    QByteArray framed(4, Qt::Uninitialized);
    qToBigEndian(quint32(message.size()), framed.data());
    socket_.write(framed + message);
}

void CastSession::readMessages()
{
    input_ += socket_.readAll();
    while (input_.size() >= 4) {
        const auto size = qFromBigEndian<quint32>(input_.constData());
        if (size > 65536) { fail(QStringLiteral("Invalid receiver response.")); return; }
        if (input_.size() < 4 + size) return;
        const QByteArray message = input_.mid(4, size);
        input_.remove(0, 4 + size);
        qsizetype offset = 0;
        QString sender;
        QString nameSpace;
        QJsonObject payload;
        while (offset < message.size()) {
            quint64 tag = 0;
            quint64 value = 0;
            if (!readVarint(message, offset, tag) || !readVarint(message, offset, value)) break;
            if ((tag & 7) == 0) continue;
            if ((tag & 7) != 2 || value > quint64(message.size() - offset)) break;
            const auto bytes = message.mid(offset, qsizetype(value));
            offset += qsizetype(value);
            switch (tag >> 3) {
            case 2: sender = QString::fromUtf8(bytes); break;
            case 4: nameSpace = QString::fromUtf8(bytes); break;
            case 6: payload = QJsonDocument::fromJson(bytes).object(); break;
            }
        }
        handleMessage(sender, nameSpace, payload);
    }
}

void CastSession::handleMessage(const QString &sender, const QString &nameSpace, const QJsonObject &payload)
{
    const QString type = payload.value(QStringLiteral("type")).toString();
    if (nameSpace == heartbeat && type == QLatin1String("PING") && !sender.isEmpty()) {
        send(sender, heartbeat, {{QStringLiteral("type"), QStringLiteral("PONG")}});
        return;
    }
    if (nameSpace == receiver && type == QLatin1String("LAUNCH_ERROR")) {
        fail(QStringLiteral("The default media receiver could not start."));
        return;
    }
    if (nameSpace == receiver && type == QLatin1String("RECEIVER_STATUS") && !loaded_) {
        const auto apps = payload.value(QStringLiteral("status")).toObject().value(QStringLiteral("applications")).toArray();
        for (const auto &item : apps) {
            const auto app = item.toObject();
            if (app.value(QStringLiteral("appId")).toString() != appId) continue;
            const auto transport = app.value(QStringLiteral("transportId")).toString();
            if (transport.isEmpty()) continue;
            loaded_ = true;
            send(transport, connection, {{QStringLiteral("type"), QStringLiteral("CONNECT")}});
            const QJsonObject data{{QStringLiteral("contentId"), object_.resourceUrl},
                                   {QStringLiteral("contentType"), object_.mime},
                                   {QStringLiteral("streamType"), QStringLiteral("BUFFERED")},
                                   {QStringLiteral("metadata"), QJsonObject{{QStringLiteral("metadataType"), 0},
                                                                            {QStringLiteral("title"), object_.title}}}};
            send(transport, media, {{QStringLiteral("type"), QStringLiteral("LOAD")}, {QStringLiteral("requestId"), 2},
                                   {QStringLiteral("autoplay"), true}, {QStringLiteral("media"), data}});
            break;
        }
    }
    if (nameSpace == media && (type == QLatin1String("LOAD_FAILED") || type == QLatin1String("LOAD_CANCELLED"))) {
        fail(QStringLiteral("The receiver could not load this media format."));
    } else if (nameSpace == media && type == QLatin1String("MEDIA_STATUS") && !finished_) {
        const auto states = payload.value(QStringLiteral("status")).toArray();
        if (!states.isEmpty() && states.first().toObject().value(QStringLiteral("playerState")).toString() == QLatin1String("PLAYING")) {
            finished_ = true;
            emit statusChanged(true, QString());
        }
    }
}

void CastSession::fail(const QString &message)
{
    if (!finished_) emit statusChanged(false, message);
    finished_ = true;
    socket_.abort();
    deleteLater();
}

} // namespace lmp
