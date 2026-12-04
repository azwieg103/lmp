// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("lmp"));
    QApplication::setApplicationVersion(QStringLiteral(LMP_VERSION));
    QApplication::setOrganizationName(QStringLiteral("Zwiegnet"));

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
    parser.process(application);

    lmp::MainWindow window;
    window.show();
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
