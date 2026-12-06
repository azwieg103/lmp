// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dlna.h"

#include <QObject>
#include <QJsonObject>
#include <QSslSocket>

namespace lmp {

class CastSession : public QObject {
    Q_OBJECT
public:
    CastSession(const QString &address, quint16 port, const DlnaObject &object, QObject *parent = nullptr);

signals:
    void statusChanged(bool playing, const QString &detail);

private:
    void send(const QString &target, const QString &nameSpace, const QJsonObject &payload);
    void readMessages();
    void handleMessage(const QString &sender, const QString &nameSpace, const QJsonObject &payload);
    void fail(const QString &message);

    QSslSocket socket_;
    QByteArray input_;
    DlnaObject object_;
    bool finished_ = false;
    bool loaded_ = false;
};

} // namespace lmp
