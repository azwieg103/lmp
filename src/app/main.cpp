// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"

#include "Session.h"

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
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

namespace {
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
    const QByteArray path = QFile::encodeName(QStringLiteral("/var/log/lmp/lmp-%1.log").arg(getuid()));
    int fd = ::open(path.constData(), O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
    if (fd >= 0) {
        struct stat st {};
        if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == getuid() && st.st_nlink == 1 && (st.st_mode & 0022) == 0 && ::fchmod(fd, 0644) == 0) {
            if (st.st_size >= 20 * 1024 * 1024) {
                ::close(fd);
                fd = -1;
                const QByteArray old = path + ".1";
                if (::rename(path.constData(), old.constData()) == 0)
                    fd = ::open(path.constData(), O_WRONLY | O_CREAT | O_EXCL | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
            }
            if (fd >= 0 && ::fchmod(fd, 0644) == 0) (void)::write(fd, line.constData(), size_t(line.size()));
        }
        if (fd >= 0) ::close(fd);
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
    qInfo() << "LMP startup" << LMP_VERSION;
    lmp::MainWindow window;
    window.show();
    if (parser.isSet(play)) {
        window.playLocalFile(parser.value(play));
        QTimer::singleShot(1200, &application, &QApplication::quit);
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
    qInfo() << "LMP shutdown" << result;
    return result;
}
