// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"

#include "Session.h"

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char *argv[])
{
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
