// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"

#include "Session.h"
#include "SyncLog.h"

#include <QApplication>
#include <QGuiApplication>
#include <QCommandLineParser>
#include <QTimer>
#include <QDir>
#include <QLockFile>
#include <QStandardPaths>
#include <QMessageBox>
#include <QFile>
#include <QDateTime>
#include <QMutex>
#include <QDebug>
#include <cstdio>
#include <cerrno>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/time.h>

namespace {
int &logSocketFd()
{
    static int fd = -1;
    return fd;
}

int openLogSocket()
{
    int &fd = logSocketFd();
    if (fd >= 0) return fd;
    fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    const timeval timeout{0, 200000};
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    return fd;
}

void closeLogSocket()
{
    int &fd = logSocketFd();
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

bool sendLogPacket(const QByteArray &packet)
{
    const sockaddr_un address{AF_UNIX, "/run/lmp-log.sock"};
    for (int attempt = 0; attempt < 3; ++attempt) {
        const int fd = openLogSocket();
        if (fd < 0) continue;
        const ssize_t sent = ::sendto(fd, packet.constData(), static_cast<size_t>(packet.size()), MSG_NOSIGNAL,
                                      reinterpret_cast<const sockaddr *>(&address), sizeof(address));
        if (sent >= 0) return true;
        if (errno == EINTR) continue;
        closeLogSocket();
    }
    return false;
}

void logMessage(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    static QMutex mutex;
    QMutexLocker lock(&mutex);
    const QString level = type == QtDebugMsg ? QStringLiteral("DEBUG") :
        type == QtInfoMsg ? QStringLiteral("INFO") : type == QtWarningMsg ?
        QStringLiteral("WARN") : QStringLiteral("ERROR");
    QString clean = message;
    clean.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    clean.replace(QLatin1Char('\r'), QStringLiteral("\\r"));
    const QByteArray line = QStringLiteral("%1 [%2] pid=%3 %4 %5\n")
        .arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs), level)
        .arg(QCoreApplication::applicationPid()).arg(QString::fromUtf8(context.category ? context.category : "lmp"), clean).toUtf8();
    const auto packet = (level + QLatin1Char(' ') + QString::fromUtf8(context.category ? context.category : "lmp")
                         + QLatin1Char(' ') + clean).toUtf8().left(16384);
    lmp::persistUserLogLine(QString::fromUtf8(line).trimmed());
    if (!sendLogPacket(packet)) {
        std::fputs(line.constData(), stderr);
        return;
    }
    if (type != QtInfoMsg && type != QtDebugMsg) std::fputs(line.constData(), stderr);
}
}

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("lmp"));
    QApplication::setApplicationDisplayName(QStringLiteral("Linux Media Player"));
    QApplication::setApplicationVersion(QStringLiteral(LMP_VERSION));
    QApplication::setOrganizationName(QStringLiteral("Zwiegnet"));
    QGuiApplication::setDesktopFileName(QStringLiteral("lmp"));
    QApplication::setStyle(lmp::widgetStyleName());

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Linux Media Player"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption screenshot(QStringLiteral("screenshot"),
                                  QStringLiteral("Save a picture of the window and exit."),
                                  QStringLiteral("file"));
    parser.addOption(screenshot);
    QCommandLineOption view(QStringLiteral("view"),
                            QStringLiteral("View to capture with --screenshot: library, now-playing, sync, or options."),
                            QStringLiteral("name"));
    parser.addOption(view);
    QCommandLineOption play(QStringLiteral("play"),
                            QStringLiteral("Play one file, show Now Playing, and exit."),
                            QStringLiteral("file"));
    parser.addOption(play);
    parser.process(application);

    const QString lockDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (lockDir.isEmpty() || !QDir().mkpath(lockDir)) {
        QMessageBox::critical(nullptr, QStringLiteral("Linux Media Player"),
                              QStringLiteral("Cannot establish the application runtime directory."));
        return 1;
    }
    QLockFile instanceLock(QDir(lockDir).filePath(QStringLiteral("lmp-instance.lock")));
    instanceLock.setStaleLockTime(0);
    if (!instanceLock.tryLock(0)) {
        QMessageBox::critical(nullptr, QStringLiteral("Linux Media Player"),
                              instanceLock.error() == QLockFile::LockFailedError
                                  ? QStringLiteral("A copy of Linux Media Player is already running.")
                                  : QStringLiteral("Cannot acquire the application instance lock."));
        return 1;
    }

    qInstallMessageHandler(logMessage);
    qInfo() << "APPLICATION startup" << LMP_VERSION;
    lmp::MainWindow window;
    window.show();
    if (parser.isSet(play)) {
        QObject::connect(&window, &lmp::MainWindow::playOnceFinished, &application, &QApplication::quit);
        window.playOneFileThenExit(parser.value(play));
    }
    if (parser.isSet(screenshot)) {
        const QString shotPath = parser.value(screenshot);
        const QString shotView = parser.value(view);
        QTimer::singleShot(200, &window, [&window, &application, shotPath, shotView] {
            window.documentationShot(shotView).save(shotPath);
            application.quit();
        });
    }
    const int result = application.exec();
    qInfo() << "APPLICATION shutdown" << result;
    return result;
}
