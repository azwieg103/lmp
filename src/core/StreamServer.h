// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Database.h"
#include "Dlna.h"
#include "MediaLibrary.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVector>

class QNetworkAccessManager;
class QTcpServer;
class QTcpSocket;
class QTimer;
class QUdpSocket;

namespace lmp {

struct DlnaHttpResult {
    int status = 404;
    QByteArray contentType = "text/plain; charset=utf-8";
    QByteArray body;
    QString filePath;
    qint64 offset = 0;
    qint64 length = 0;
    bool headOnly = false;
};

// Answers one complete HTTP request. File responses name a read-only path;
// nothing in this function writes, deletes, or rewrites a library file.
DlnaHttpResult handleDlnaRequest(Database *database, const HttpRequest &request, const QString &peer,
                                 const StreamPolicy &policy, const QString &friendlyName, const QString &uuid,
                                 const QString &baseUrl, int updateId, const QString &picturesFolder = QString(),
                                 const QString &videosFolder = QString(), bool videoSubfolders = false);

struct DlnaRenderer {
    QString name;
    QString location;
    QString controlUrl;
};

class StreamServer : public QObject {
    Q_OBJECT
public:
    explicit StreamServer(Database *database, QObject *parent = nullptr);

    void setFriendlyName(const QString &name);
    void setUuid(const QString &uuid);
    void setPolicy(const StreamPolicy &policy);
    void setMediaFolders(const QString &picturesFolder, const QString &videosFolder, bool videoSubfolders);
    QString friendlyName() const;
    StreamPolicy policy() const;

    bool start(quint16 port);
    void stop();
    bool isRunning() const;
    quint16 port() const;
    QString baseUrl() const;

    void discoverRenderers();
    QVector<DlnaRenderer> renderers() const;
    void playTo(const DlnaRenderer &renderer, qint64 trackId);

signals:
    void statusMessage(const QString &text);
    void renderersChanged();

private:
    void acceptConnection();
    void readSocket(QTcpSocket *socket);
    void advertise(bool alive);
    void onSsdp();
    QString lanAddress() const;
    QString trackUrl(qint64 id) const;

    Database *database_ = nullptr;
    QString friendlyName_ = QStringLiteral("Linux Media Player");
    QString uuid_;
    StreamPolicy policy_;
    QString picturesFolder_;
    QString videosFolder_;
    bool videoSubfolders_ = false;
    QTcpServer *http_ = nullptr;
    QUdpSocket *ssdp_ = nullptr;
    QUdpSocket *search_ = nullptr;
    QTimer *announce_ = nullptr;
    QNetworkAccessManager *network_ = nullptr;
    QVector<DlnaRenderer> renderers_;
    int updateId_ = 1;
};

} // namespace lmp
