// SPDX-License-Identifier: GPL-3.0-or-later

#include "Mpris.h"

#include "Volume.h"

#include <QDBusConnection>
#include <QCoreApplication>

namespace lmp {

MprisService::MprisService(QObject *parent)
    : QObject(parent)
{
    new MprisRootAdaptor(this);
    new MprisPlayerAdaptor(this);
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QString service = QStringLiteral("org.mpris.MediaPlayer2.lmp");
    if (!bus.registerService(service)) {
        service += QStringLiteral(".%1").arg(QCoreApplication::applicationPid());
        bus.registerService(service);
    }
    bus.registerObject(QStringLiteral("/org/mpris/MediaPlayer2"), this, QDBusConnection::ExportAdaptors);
}

void MprisService::setVolumePercent(int percent)
{
    percent_ = qBound(0, percent, 200);
}

void MprisService::setPlaybackStatus(const QString &status)
{
    status_ = status;
}

MprisRootAdaptor::MprisRootAdaptor(MprisService *parent)
    : QDBusAbstractAdaptor(parent)
{
    setAutoRelaySignals(true);
}

MprisPlayerAdaptor::MprisPlayerAdaptor(MprisService *parent)
    : QDBusAbstractAdaptor(parent)
    , service_(parent)
{
    setAutoRelaySignals(true);
}

double MprisPlayerAdaptor::volume() const
{
    return mprisVolumeForPercent(service_ ? service_->volumePercent() : 0);
}

void MprisPlayerAdaptor::setVolume(double value)
{
    if (!service_) {
        return;
    }
    const int percent = qBound(0, qRound(value * 100.0), 200);
    service_->setVolumePercent(percent);
    emit service_->volumeRequested(percent);
}

QString MprisPlayerAdaptor::playbackStatus() const
{
    return service_ ? service_->playbackStatus() : QStringLiteral("Stopped");
}

} // namespace lmp
