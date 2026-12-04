// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"

#include "Session.h"

#include <QApplication>
#include <QGuiApplication>
#include <QCommandLineParser>
#include <QTimer>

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
        QTimer::singleShot(150, &window, [&window, &application, shotPath] {
            window.grab().save(shotPath);
            application.quit();
        });
    }
    return application.exec();
}
