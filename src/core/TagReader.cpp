// SPDX-License-Identifier: GPL-3.0-or-later

#include "TagReader.h"

#include <QFile>
#include <QFileInfo>

#include <attachedpictureframe.h>
#include <asffile.h>
#include <asftag.h>
#include <fileref.h>
#include <flacfile.h>
#include <id3v2tag.h>
#include <mp4file.h>
#include <mpegfile.h>
#include <tpropertymap.h>
#include <wavfile.h>

namespace lmp {
namespace {

QString toQ(const TagLib::String &value)
{
    return QString::fromUtf8(value.toCString(true)).trimmed();
}

QString property(const TagLib::PropertyMap &map, const char *key)
{
    const TagLib::StringList values = map[key];
    if (values.isEmpty()) {
        return {};
    }
    return toQ(values.front());
}

int leadingInt(const QString &text)
{
    int value = 0;
    int index = 0;
    while (index < text.size() && text.at(index).isDigit()) {
        value = value * 10 + text.at(index).digitValue();
        ++index;
    }
    return index == 0 ? 0 : value;
}

void takePicture(Tags *tags, const TagLib::ByteVector &bytes, const TagLib::String &mime)
{
    if (bytes.isEmpty() || !tags->picture.isEmpty()) {
        return;
    }
    tags->picture = QByteArray(bytes.data(), static_cast<int>(bytes.size()));
    tags->pictureMime = toQ(mime);
}

void readPictures(const QString &path, Tags *tags)
{
    const QByteArray encoded = QFile::encodeName(path);
    const char *name = encoded.constData();
    TagLib::MPEG::File mpeg(name, false);
    if (mpeg.isValid() && mpeg.ID3v2Tag()) {
        const auto frames = mpeg.ID3v2Tag()->frameListMap()["APIC"];
        if (!frames.isEmpty()) {
            auto *picture = dynamic_cast<TagLib::ID3v2::AttachedPictureFrame *>(frames.front());
            if (picture) {
                takePicture(tags, picture->picture(), picture->mimeType());
            }
        }
        return;
    }
    TagLib::FLAC::File flac(name, false);
    if (flac.isValid()) {
        const auto pictures = flac.pictureList();
        if (!pictures.isEmpty() && pictures.front()) {
            takePicture(tags, pictures.front()->data(), pictures.front()->mimeType());
        }
        return;
    }
    TagLib::MP4::File mp4(name, false);
    if (mp4.isValid() && mp4.tag()) {
        const TagLib::MP4::Item item = mp4.tag()->item("covr");
        if (item.isValid()) {
            const auto covers = item.toCoverArtList();
            if (!covers.isEmpty()) {
                const char *mime = covers.front().format() == TagLib::MP4::CoverArt::PNG ? "image/png" : "image/jpeg";
                takePicture(tags, covers.front().data(), mime);
            }
        }
        return;
    }
    TagLib::ASF::File asf(name, false);
    if (asf.isValid() && asf.tag()) {
        const auto pictures = asf.tag()->attribute("WM/Picture");
        if (!pictures.isEmpty()) {
            const TagLib::ASF::Picture picture = pictures.front().toPicture();
            takePicture(tags, picture.picture(), picture.mimeType());
        }
        return;
    }
    TagLib::RIFF::WAV::File wav(name, false);
    if (wav.isValid() && wav.hasID3v2Tag()) {
        const auto frames = wav.ID3v2Tag()->frameListMap()["APIC"];
        if (!frames.isEmpty()) {
            auto *picture = dynamic_cast<TagLib::ID3v2::AttachedPictureFrame *>(frames.front());
            if (picture) {
                takePicture(tags, picture->picture(), picture->mimeType());
            }
        }
    }
}

} // namespace

QStringList audioExtensions()
{
    return {QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("ogg"), QStringLiteral("oga"),
            QStringLiteral("opus"), QStringLiteral("m4a"), QStringLiteral("aac"), QStringLiteral("mp4"),
            QStringLiteral("wma"), QStringLiteral("asf"), QStringLiteral("wav")};
}

bool isAudioPath(const QString &path)
{
    return audioExtensions().contains(QFileInfo(path).suffix().toLower());
}

Tags readTags(const QString &path)
{
    Tags tags;
    const QByteArray encoded = QFile::encodeName(path);
    TagLib::FileRef file(encoded.constData(), true, TagLib::AudioProperties::Average);
    if (file.isNull() || !file.file()) {
        return tags;
    }
    tags.ok = true;
    const TagLib::PropertyMap map = file.file()->properties();
    tags.title = property(map, "TITLE");
    tags.artist = property(map, "ARTIST");
    tags.albumArtist = property(map, "ALBUMARTIST");
    if (tags.albumArtist.isEmpty()) {
        tags.albumArtist = property(map, "ALBUM ARTIST");
    }
    tags.album = property(map, "ALBUM");
    tags.genre = property(map, "GENRE");
    tags.composer = property(map, "COMPOSER");
    tags.year = leadingInt(property(map, "DATE"));
    if (tags.year == 0) {
        tags.year = leadingInt(property(map, "YEAR"));
    }
    tags.trackNumber = leadingInt(property(map, "TRACKNUMBER"));
    tags.discNumber = leadingInt(property(map, "DISCNUMBER"));
    if (file.tag()) {
        if (tags.title.isEmpty()) {
            tags.title = toQ(file.tag()->title());
        }
        if (tags.artist.isEmpty()) {
            tags.artist = toQ(file.tag()->artist());
        }
        if (tags.album.isEmpty()) {
            tags.album = toQ(file.tag()->album());
        }
        if (tags.genre.isEmpty()) {
            tags.genre = toQ(file.tag()->genre());
        }
        if (tags.year == 0) {
            tags.year = static_cast<int>(file.tag()->year());
        }
        if (tags.trackNumber == 0) {
            tags.trackNumber = static_cast<int>(file.tag()->track());
        }
    }
    if (file.audioProperties()) {
        tags.durationMs = file.audioProperties()->lengthInMilliseconds();
        tags.bitrate = file.audioProperties()->bitrate();
    }
    readPictures(path, &tags);
    return tags;
}

bool writeTags(const QString &path, const Tags &tags, QString *error)
{
    const QByteArray encoded = QFile::encodeName(path);
    TagLib::FileRef file(encoded.constData(), true, TagLib::AudioProperties::Fast);
    if (file.isNull() || !file.file()) {
        if (error) {
            *error = QStringLiteral("This file cannot store tags.");
        }
        return false;
    }
    TagLib::PropertyMap map = file.file()->properties();
    const auto put = [&map](const char *key, const QString &value) {
        const TagLib::String text(value.toUtf8().constData(), TagLib::String::UTF8);
        if (value.isEmpty()) {
            map.erase(key);
        } else {
            map.replace(key, text);
        }
    };
    put("TITLE", tags.title);
    put("ARTIST", tags.artist);
    put("ALBUMARTIST", tags.albumArtist);
    put("ALBUM", tags.album);
    put("GENRE", tags.genre);
    put("COMPOSER", tags.composer);
    put("DATE", tags.year > 0 ? QString::number(tags.year) : QString());
    put("TRACKNUMBER", tags.trackNumber > 0 ? QString::number(tags.trackNumber) : QString());
    put("DISCNUMBER", tags.discNumber > 0 ? QString::number(tags.discNumber) : QString());
    file.file()->setProperties(map);
    if (!file.save()) {
        if (error) {
            *error = QStringLiteral("The tags could not be saved.");
        }
        return false;
    }
    return QFileInfo::exists(path);
}

} // namespace lmp
