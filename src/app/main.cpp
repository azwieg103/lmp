// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"

#include "Session.h"

#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QTimer>
#include <QDir>
#include <QLockFile>
#include <QStandardPaths>
#include <QDebug>

namespace {

// The RPM carries Qt WebEngine under LMP_PRIVATE_RUNTIME. qt.conf sends
// QtWebEngineProcess there, and these variables send the resources and locales
// with it. A build without that runtime keeps the system process. The sandbox
// stays on; tests turn it off in their own environment.
void configureWebEngineRuntime()
{
    const QString bundledRoot = QStringLiteral(LMP_PRIVATE_RUNTIME);
    const QString bundledProcess = bundledRoot + QStringLiteral("/QtWebEngineProcess");
    if (QFileInfo::exists(bundledProcess)) {
        qputenv("QTWEBENGINEPROCESS_PATH", QFile::encodeName(bundledProcess));
        qputenv("QTWEBENGINE_RESOURCES_PATH", QFile::encodeName(bundledRoot + QStringLiteral("/resources")));
        const QString locales = bundledRoot + QStringLiteral("/translations/qtwebengine_locales");
        if (QFileInfo::exists(locales)) {
            qputenv("QTWEBENGINE_LOCALES_PATH", QFile::encodeName(locales));
        }
        return;
    }
    const QStringList systemProcesses = {
        QStringLiteral("/usr/lib64/qt6/libexec/QtWebEngineProcess"),
        QStringLiteral("/usr/lib/qt6/libexec/QtWebEngineProcess"),
        QStringLiteral("/usr/libexec/QtWebEngineProcess"),
    };
    for (const QString &candidate : systemProcesses) {
        if (QFileInfo::exists(candidate)) {
            qputenv("QTWEBENGINEPROCESS_PATH", QFile::encodeName(candidate));
            return;
        }
    }
}

} // namespace

int main(int argc, char *argv[])
{
    configureWebEngineRuntime();
    // --help and --version are answered before a window exists. A machine with
    // no display can still print them. The offscreen plugin is part of qt6-qtbase-gui.
    for (int i = 1; i < argc; ++i) {
        const QByteArray argument(argv[i]);
        if ((argument == "--version" || argument == "-v" || argument == "--help" || argument == "-h")
            && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
            qputenv("QT_QPA_PLATFORM", "offscreen");
            break;
        }
    }
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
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
                            QStringLiteral("View to capture with --screenshot: library, now-playing, sync, options, about, or youtube."),
                            QStringLiteral("name"));
    parser.addOption(view);
    QCommandLineOption play(QStringLiteral("play"),
                            QStringLiteral("Play one file, show Now Playing, and exit."),
                            QStringLiteral("file"));
    parser.addOption(play);
    parser.process(application);

    // Hold a per-user lock for the entire application lifetime, before opening the library.
    const QString lockDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (lockDir.isEmpty() || !QDir().mkpath(lockDir)) {
        qCritical("Cannot establish the LMP runtime directory.");
        return 1;
    }
    QLockFile instanceLock(QDir(lockDir).filePath(QStringLiteral("lmp-instance.lock")));
    instanceLock.setStaleLockTime(0);
    if (!instanceLock.tryLock(0)) {
        if (instanceLock.error() == QLockFile::LockFailedError) {
            qInfo("Linux Media Player is already running.");
            return 0;
        }
        qCritical("Cannot acquire the LMP instance lock.");
        return 1;
    }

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
    return application.exec();
}
