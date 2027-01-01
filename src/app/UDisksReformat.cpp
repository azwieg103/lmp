// SPDX-License-Identifier: GPL-3.0-or-later

#include "UDisksReformat.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QThread>
#include <QVariantMap>

#include <QDebug>

namespace lmp {
namespace {

constexpr int kShortTimeoutMs = 60 * 1000;
constexpr int kFormatTimeoutMs = 15 * 60 * 1000;

QString dbusFailure(const QDBusMessage &reply)
{
    return usbReformatDbusError(reply.errorName(), reply.errorMessage());
}

QDBusMessage callUDisks(const QString &path, const QString &interface, const QString &method,
                        const QVariantList &arguments, int timeoutMs)
{
    QDBusMessage request = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.UDisks2"), path, interface, method);
    request.setArguments(arguments);
    return QDBusConnection::systemBus().call(request, QDBus::Block, timeoutMs);
}

QVariant readProperty(const QString &path, const QString &interface, const QString &name)
{
    QDBusInterface props(QStringLiteral("org.freedesktop.UDisks2"), path,
                         QStringLiteral("org.freedesktop.DBus.Properties"),
                         QDBusConnection::systemBus());
    const QDBusReply<QDBusVariant> reply = props.call(QStringLiteral("Get"), interface, name);
    if (!reply.isValid()) {
        return {};
    }
    return reply.value().variant();
}

QByteArray normalizedDeviceBytes(QByteArray bytes)
{
    if (bytes.endsWith('\0')) {
        bytes.chop(1);
    }
    return bytes;
}

bool devicePropertyMatches(const QVariant &value, const QString &devicePath)
{
    const QByteArray want = QFile::encodeName(devicePath);
    if (normalizedDeviceBytes(value.toByteArray()) == want) {
        return true;
    }
    const QDBusArgument argument = value.value<QDBusArgument>();
    if (argument.currentType() != QDBusArgument::ArrayType) {
        return false;
    }
    QByteArray bytes;
    argument.beginArray();
    while (!argument.atEnd()) {
        uchar ch = 0;
        argument >> ch;
        bytes.append(char(ch));
    }
    argument.endArray();
    return normalizedDeviceBytes(bytes) == want;
}

QString findBlockObject(const QString &devicePath)
{
    const QString kernel = QFileInfo(devicePath).fileName();
    const QString guessed = QStringLiteral("/org/freedesktop/UDisks2/block_devices/") + kernel;
    if (devicePropertyMatches(readProperty(guessed, QStringLiteral("org.freedesktop.UDisks2.Block"),
                                           QStringLiteral("Device")),
                              devicePath)) {
        return guessed;
    }

    const QDBusMessage reply = callUDisks(QStringLiteral("/org/freedesktop/UDisks2"),
                                          QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                          QStringLiteral("GetManagedObjects"), {}, kShortTimeoutMs);
    if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty()) {
        return {};
    }

    const QDBusArgument argument = reply.arguments().constFirst().value<QDBusArgument>();
    argument.beginMap();
    while (!argument.atEnd()) {
        argument.beginMapEntry();
        QDBusObjectPath objectPath;
        argument >> objectPath;
        argument.beginMap();
        bool match = false;
        while (!argument.atEnd()) {
            argument.beginMapEntry();
            QString interface;
            argument >> interface;
            QVariantMap properties;
            argument >> properties;
            argument.endMapEntry();
            if (interface == QLatin1String("org.freedesktop.UDisks2.Block")
                && devicePropertyMatches(properties.value(QStringLiteral("Device")), devicePath)) {
                match = true;
            }
        }
        argument.endMap();
        argument.endMapEntry();
        if (match) {
            argument.endMap();
            return objectPath.path();
        }
    }
    argument.endMap();
    return {};
}

bool filesystemPresent(const QString &objectPath)
{
    return !readProperty(objectPath, QStringLiteral("org.freedesktop.UDisks2.Block"),
                         QStringLiteral("IdType")).toString().isEmpty();
}

QStringList mountPoints(const QString &objectPath)
{
    QStringList mounts;
    const QVariant value = readProperty(objectPath, QStringLiteral("org.freedesktop.UDisks2.Filesystem"),
                                        QStringLiteral("MountPoints"));
    const QDBusArgument argument = value.value<QDBusArgument>();
    if (argument.currentType() != QDBusArgument::ArrayType) {
        return mounts;
    }
    argument.beginArray();
    while (!argument.atEnd()) {
        QByteArray entry;
        if (argument.currentType() == QDBusArgument::ArrayType) {
            argument.beginArray();
            while (!argument.atEnd()) {
                uchar ch = 0;
                argument >> ch;
                entry.append(char(ch));
            }
            argument.endArray();
        } else {
            argument >> entry;
        }
        entry = normalizedDeviceBytes(entry);
        if (!entry.isEmpty()) {
            mounts.append(QFile::decodeName(entry));
        }
    }
    argument.endArray();
    return mounts;
}

bool waitForFilesystem(const QString &objectPath, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (filesystemPresent(objectPath)) {
            return true;
        }
        QThread::msleep(200);
    }
    return filesystemPresent(objectPath);
}

bool tryRemount(const QString &objectPath, QString *mountPoint, QString *error)
{
    const QDBusMessage reply = callUDisks(objectPath, QStringLiteral("org.freedesktop.UDisks2.Filesystem"),
                                          QStringLiteral("Mount"), {QVariantMap{}}, kShortTimeoutMs);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        if (error) {
            *error = dbusFailure(reply);
        }
        return false;
    }
    if (mountPoint && !reply.arguments().isEmpty()) {
        *mountPoint = reply.arguments().constFirst().toString();
    }
    return true;
}

} // namespace

UDisksReformatResult reformatUsbVolume(const VolumeInfo &volume)
{
    UDisksReformatResult result;
    result.devicePath = volume.devicePath;
    result.label = preservedVolumeLabel(volume.label);
    result.fsType = udisksFormatType(volume.fsType);
    qInfo() << "SYNC reformat started" << volume.devicePath << result.fsType << result.label
            << volume.mountPoint;

    if (!QDBusConnection::systemBus().isConnected()) {
        result.error = QStringLiteral("The system D-Bus is not available, so UDisks2 cannot format the drive.");
        qWarning() << "SYNC reformat failed" << result.error;
        return result;
    }

    const QString objectPath = findBlockObject(volume.devicePath);
    if (objectPath.isEmpty()) {
        result.error = QStringLiteral("UDisks2 did not publish a block object for %1.").arg(volume.devicePath);
        qWarning() << "SYNC reformat failed" << result.error;
        return result;
    }

    const bool wasMounted = !mountPoints(objectPath).isEmpty() || QFileInfo(volume.mountPoint).isDir();
    if (wasMounted) {
        qInfo() << "SYNC reformat unmount" << volume.devicePath;
        const QDBusMessage unmount = callUDisks(objectPath, QStringLiteral("org.freedesktop.UDisks2.Filesystem"),
                                                QStringLiteral("Unmount"), {QVariantMap{}}, kShortTimeoutMs);
        if (unmount.type() == QDBusMessage::ErrorMessage) {
            result.error = dbusFailure(unmount);
            qWarning() << "SYNC reformat failed" << result.error;
            return result;
        }
    }

    qInfo() << "SYNC reformat format" << volume.devicePath << result.fsType << result.label;
    QVariantMap formatOptions;
    if (!result.label.isEmpty() && result.label != QLatin1String("Removable Disk")) {
        formatOptions.insert(QStringLiteral("label"), result.label);
    }
    formatOptions.insert(QStringLiteral("update-partition-type"), true);
    const QDBusMessage formatted = callUDisks(objectPath, QStringLiteral("org.freedesktop.UDisks2.Block"),
                                              QStringLiteral("Format"),
                                              {result.fsType, formatOptions}, kFormatTimeoutMs);
    if (formatted.type() == QDBusMessage::ErrorMessage) {
        result.error = dbusFailure(formatted);
        qWarning() << "SYNC reformat failed" << result.error;
        QString remountError;
        if (wasMounted && waitForFilesystem(objectPath, 5000)) {
            qInfo() << "SYNC reformat remount after format failure" << volume.devicePath;
            tryRemount(objectPath, &result.mountPoint, &remountError);
        }
        if (!remountError.isEmpty()) {
            result.error += QLatin1Char(' ') + remountError;
        }
        return result;
    }

    if (!waitForFilesystem(objectPath, 15000)) {
        result.error = QStringLiteral("The drive was formatted, but UDisks2 did not publish a filesystem to remount.");
        qWarning() << "SYNC reformat failed" << result.error;
        return result;
    }

    qInfo() << "SYNC reformat mount" << volume.devicePath;
    QString mountError;
    if (!tryRemount(objectPath, &result.mountPoint, &mountError)) {
        result.error = QStringLiteral("The drive was formatted, but remounting failed. %1").arg(mountError);
        qWarning() << "SYNC reformat failed" << result.error;
        return result;
    }

    result.volumeKey = readProperty(objectPath, QStringLiteral("org.freedesktop.UDisks2.Block"),
                                    QStringLiteral("IdUUID")).toString();
    const QString newLabel = readProperty(objectPath, QStringLiteral("org.freedesktop.UDisks2.Block"),
                                          QStringLiteral("IdLabel")).toString();
    const QString newType = readProperty(objectPath, QStringLiteral("org.freedesktop.UDisks2.Block"),
                                         QStringLiteral("IdType")).toString();
    if (!newLabel.isEmpty()) {
        result.label = newLabel;
    }
    if (!newType.isEmpty()) {
        result.fsType = newType;
    }
    if (result.mountPoint.isEmpty()) {
        const QStringList mounts = mountPoints(objectPath);
        if (!mounts.isEmpty()) {
            result.mountPoint = mounts.constFirst();
        }
    }
    if (result.volumeKey.isEmpty()) {
        result.volumeKey = QStringLiteral("dev:%1").arg(volume.devicePath);
    }
    result.ok = true;
    qInfo() << "SYNC reformat complete" << volume.devicePath << result.mountPoint << result.volumeKey
            << result.fsType << result.label;
    return result;
}

} // namespace lmp
