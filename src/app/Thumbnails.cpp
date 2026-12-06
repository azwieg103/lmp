// SPDX-License-Identifier: GPL-3.0-or-later

#include "Thumbnails.h"

#include "MediaLibrary.h"
#include "Paths.h"

#include <QDir>
#include <QDateTime>
#include <QSaveFile>
#include <QFileInfo>
#include <QImageReader>
#include <QUrl>

#include <cstring>

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/pbutils/pbutils.h>
#include <gst/video/video-frame.h>

namespace lmp {
namespace {

QImage scalePreview(const QImage &image)
{
    if (image.isNull()) {
        return {};
    }
    return image.scaled(320, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

QImage readCached(const QString &path)
{
    QImage image(path);
    return image.isNull() ? QImage() : scalePreview(image);
}

QImage grabVideoFrame(const QString &path, qint64 *durationMs)
{
    if (durationMs) {
        *durationMs = 0;
    }
    GstElement *playbin = gst_element_factory_make("playbin", "lmp-thumb");
    if (!playbin) {
        return {};
    }
    GError *error = nullptr;
    GstElement *videoBin = gst_parse_bin_from_description(
        "videoconvert ! videoscale ! appsink name=frames", TRUE, &error);
    GstElement *audio = gst_element_factory_make("fakesink", "lmp-thumb-audio");
    if (!videoBin || !audio || error) {
        qWarning("Could not build a thumbnail pipeline%s.", error ? error->message : "");
        if (error) {
            g_error_free(error);
        }
        if (videoBin) {
            gst_object_unref(videoBin);
        }
        if (audio) {
            gst_object_unref(audio);
        }
        gst_object_unref(playbin);
        return {};
    }
    g_object_set(audio, "sync", FALSE, "silent", TRUE, nullptr);
    if (GstElement *frames = gst_bin_get_by_name(GST_BIN(videoBin), "frames")) {
        GstCaps *caps = gst_caps_from_string("video/x-raw,format=BGRA,width=320,height=180");
        g_object_set(frames, "caps", caps, "sync", FALSE, "max-buffers", 1, "drop", TRUE, nullptr);
        gst_caps_unref(caps);
        gst_object_unref(frames);
    }
    if (g_object_is_floating(G_OBJECT(videoBin))) {
        gst_object_ref_sink(videoBin);
    }
    if (g_object_is_floating(G_OBJECT(audio))) {
        gst_object_ref_sink(audio);
    }
    g_object_set(playbin, "video-sink", videoBin, "audio-sink", audio, nullptr);
    gst_object_unref(videoBin);
    gst_object_unref(audio);

    const QByteArray uri = QUrl::fromLocalFile(path).toEncoded();
    g_object_set(playbin, "uri", uri.constData(), nullptr);
    QImage image;
    if (gst_element_set_state(playbin, GST_STATE_PAUSED) != GST_STATE_CHANGE_FAILURE) {
        GstBus *bus = gst_element_get_bus(playbin);
        GstMessage *message = gst_bus_timed_pop_filtered(
            bus, 4 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_ASYNC_DONE | GST_MESSAGE_ERROR));
        if (message && GST_MESSAGE_TYPE(message) == GST_MESSAGE_ASYNC_DONE) {
            gint64 duration = 0;
            if (gst_element_query_duration(playbin, GST_FORMAT_TIME, &duration) && duration > 0) {
                if (durationMs) {
                    *durationMs = duration / GST_MSECOND;
                }
                const gint64 target = duration / 10;
                gst_element_seek_simple(playbin, GST_FORMAT_TIME,
                                        static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT), target);
                GstMessage *seekDone = gst_bus_timed_pop_filtered(
                    bus, 3 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_ASYNC_DONE | GST_MESSAGE_ERROR));
                if (seekDone) {
                    gst_message_unref(seekDone);
                }
            }
            GstElement *frames = gst_bin_get_by_name(GST_BIN(videoBin), "frames");
            if (frames) {
                GstSample *sample = gst_app_sink_try_pull_preroll(GST_APP_SINK(frames), 2 * GST_SECOND);
                if (!sample) {
                    sample = gst_app_sink_try_pull_sample(GST_APP_SINK(frames), GST_SECOND);
                }
                if (sample) {
                    GstCaps *caps = gst_sample_get_caps(sample);
                    GstBuffer *buffer = gst_sample_get_buffer(sample);
                    GstVideoInfo info;
                    if (caps && buffer && gst_video_info_from_caps(&info, caps)) {
                        GstVideoFrame frame;
                        if (gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) {
                            const int width = GST_VIDEO_FRAME_WIDTH(&frame);
                            const int height = GST_VIDEO_FRAME_HEIGHT(&frame);
                            const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
                            const auto *source = static_cast<const uchar *>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));
                            if (width > 0 && height > 0 && source && stride >= width * 4) {
                                image = QImage(width, height, QImage::Format_ARGB32);
                                for (int y = 0; y < height; ++y) {
                                    memcpy(image.scanLine(y), source + static_cast<size_t>(y) * static_cast<size_t>(stride),
                                           static_cast<size_t>(width) * 4);
                                }
                            }
                            gst_video_frame_unmap(&frame);
                        }
                    }
                    gst_sample_unref(sample);
                }
                gst_object_unref(frames);
            }
        }
        if (message) {
            gst_message_unref(message);
        }
        gst_object_unref(bus);
    }
    gst_element_set_state(playbin, GST_STATE_NULL);
    gst_object_unref(playbin);
    return scalePreview(image);
}

} // namespace

bool fileHasVideoStream(const QString &path)
{
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        return false;
    }
    if (isPicturePath(path)) {
        return false;
    }
    const QString suffix = QFileInfo(path).suffix().toLower();
    const QStringList audioOnly = {QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("ogg"),
                                   QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("wav"),
                                   QStringLiteral("wma"), QStringLiteral("aac")};
    if (audioOnly.contains(suffix)) {
        return false;
    }
    GError *error = nullptr;
    GstDiscoverer *discoverer = gst_discoverer_new(2 * GST_SECOND, &error);
    if (!discoverer || error) {
        qWarning("Could not inspect %s for video.", qPrintable(path));
        if (error) {
            g_error_free(error);
        }
        if (discoverer) {
            g_object_unref(discoverer);
        }
        return isVideoPath(path);
    }
    const QByteArray uri = QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()).toEncoded();
    GstDiscovererInfo *info = gst_discoverer_discover_uri(discoverer, uri.constData(), &error);
    bool video = false;
    if (info) {
        GList *streams = gst_discoverer_info_get_video_streams(info);
        video = streams != nullptr;
        if (streams) {
            gst_discoverer_stream_info_list_free(streams);
        }
        gst_discoverer_info_unref(info);
    }
    if (error) {
        qWarning("%s", error->message);
        g_error_free(error);
    }
    g_object_unref(discoverer);
    return video;
}

MediaPreview loadMediaPreview(const QString &path, const QString &cacheRoot, bool picture)
{
    MediaPreview preview;
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        return preview;
    }
    const QString cached = lmpThumbnailPath(cacheRoot, path);
    auto save = [&] {
        if (preview.image.isNull()) return;
        QDir().mkpath(QFileInfo(cached).absolutePath());
        QSaveFile output(cached);
        if (output.open(QIODevice::WriteOnly) && preview.image.save(&output, "PNG")) output.commit();
    };
    if (picture) {
        preview.image = readCached(cached);
        if (!preview.image.isNull()) return preview;
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QSize source = reader.size();
        if (source.isValid()) {
            reader.setScaledSize(source.scaled(320, 180, Qt::KeepAspectRatio));
        }
        preview.image = reader.read();
        save();
        return preview;
    }
    const QString desktop = freedesktopThumbnail(path);
    if (!desktop.isEmpty() && QFileInfo(desktop).lastModified() >= QFileInfo(path).lastModified()) {
        preview.image = readCached(desktop);
        if (!preview.image.isNull()) {
            return preview;
        }
    }
    if (QFileInfo::exists(cached)) {
        preview.image = readCached(cached);
        if (!preview.image.isNull()) {
            return preview;
        }
    }
    preview.image = grabVideoFrame(path, &preview.durationMs);
    save();
    return preview;
}

} // namespace lmp
