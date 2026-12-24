// SPDX-License-Identifier: GPL-3.0-or-later

#include "Vehicle.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

#include <algorithm>
#include <iostream>

namespace {

QByteArray readAll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

QString findTrack(const QString &album, const QString &name)
{
    const QString inAlbum = QDir(album).filePath(name);
    if (QFileInfo::exists(inAlbum)) {
        return inAlbum;
    }
    const QDir parent = QFileInfo(album).dir();
    const QStringList staging = parent.entryList({QStringLiteral(".lmp-reorder*")},
                                                 QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const QString &folder : staging) {
        const QString staged = parent.filePath(folder + QLatin1Char('/') + name);
        if (QFileInfo::exists(staged)) {
            return staged;
        }
    }
    return {};
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 2) {
        std::cerr << "usage: lmp-reorder-moveback-check <album>\n";
        return 2;
    }

    const QString album = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
    const QStringList current = QDir(album).entryList(QDir::Files, QDir::NoSort);
    if (current.size() < 2) {
        std::cerr << "need at least two tracks in " << qPrintable(album) << "\n";
        return 2;
    }

    QStringList desired = current;
    std::reverse(desired.begin(), desired.end());
    if (desired == current) {
        std::cerr << "could not produce a different playback order\n";
        return 2;
    }

    QString error;
    const bool ok = lmp::orderDirectoryForPlayback(album, desired, &error);
    if (ok) {
        std::cerr << "reorder succeeded even though move-back should fail\n";
        return 3;
    }
    if (error.isEmpty()) {
        std::cerr << "reorder failed without an error message\n";
        return 4;
    }

    for (const QString &name : current) {
        const QString found = findTrack(album, name);
        if (found.isEmpty()) {
            std::cerr << "lost track " << qPrintable(name) << " after move-back failure\n";
            return 5;
        }
        if (readAll(found) != name.toUtf8()) {
            std::cerr << "track " << qPrintable(name) << " was rewritten or truncated\n";
            return 6;
        }
    }
    return 0;
}
