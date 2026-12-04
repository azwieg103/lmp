// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDBusAbstractAdaptor>
#include <QObject>
#include <QString>

namespace lmp {

class MprisService : public QObject {
    Q_OBJECT
public:
    explicit MprisService(QObject *parent = nullptr);
    void setVolumePercent(int percent);
    void setPlaybackStatus(const QString &status);
    int volumePercent() const { return percent_; }
    QString playbackStatus() const { return status_; }

signals:
    void volumeRequested(int percent);

private:
    int percent_ = 80;
    QString status_ = QStringLiteral("Stopped");
};

class MprisRootAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ canQuit CONSTANT)
    Q_PROPERTY(QString Identity READ identity CONSTANT)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry CONSTANT)
public:
    explicit MprisRootAdaptor(MprisService *parent);
    bool canQuit() const { return false; }
    QString identity() const { return QStringLiteral("Linux Media Player"); }
    QString desktopEntry() const { return QStringLiteral("lmp"); }
};

class MprisPlayerAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(bool CanControl READ canControl CONSTANT)
public:
    explicit MprisPlayerAdaptor(MprisService *parent);
    double volume() const;
    void setVolume(double value);
    QString playbackStatus() const;
    bool canControl() const { return true; }

private:
    MprisService *service_ = nullptr;
};

} // namespace lmp
