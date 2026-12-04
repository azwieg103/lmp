// SPDX-License-Identifier: GPL-3.0-or-later

#include "PlaybackEngine.h"

#include <QImage>
#include <QTimer>
#include <QUrl>

#include <cstring>

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/video-frame.h>

namespace lmp {

struct PlaybackEngine::Impl {
    GstElement *playbin = nullptr;
    bool ready = false;
    int volume = 80;
    bool muted = false;
    int state = 0;
    QString path;
    bool gapless = true;
    int fadeInMs = 0;
    bool volumeLeveling = false;
    QString outputDevice;
    QTimer *fadeTimer = nullptr;
    int fadeStep = 0;
};

void setPlayFlags(GstElement *playbin, bool video)
{
    gint flags = 0;
    g_object_get(playbin, "flags", &flags, nullptr);
    constexpr int kVideo = 1 << 0;
    constexpr int kAudio = 1 << 1;
    constexpr int kVis = 1 << 3;
    flags = video ? (flags | kVideo) : (flags & ~kVideo);
    flags |= kAudio;
    flags &= ~kVis;
    g_object_set(playbin, "flags", flags, nullptr);
}

GstElement *fakeVideoSink()
{
    GstElement *sink = gst_element_factory_make("fakesink", "lmp-video-off");
    if (sink) {
        g_object_set(sink, "sync", FALSE, "silent", TRUE, nullptr);
    }
    return sink;
}

void useFakeVideo(GstElement *playbin)
{
    if (GstElement *sink = fakeVideoSink()) {
        g_object_set(playbin, "video-sink", sink, nullptr);
        gst_object_unref(sink);
    }
    setPlayFlags(playbin, false);
}

int deliverVideoSample(void *sink, void *enginePtr)
{
    auto *engine = static_cast<PlaybackEngine *>(enginePtr);
    auto *appsink = static_cast<GstAppSink *>(sink);
    if (!engine || !engine->acceptVideo_.load() || !appsink) {
        return GST_FLOW_OK;
    }
    GstSample *sample = gst_app_sink_pull_sample(appsink);
    if (!sample) {
        return GST_FLOW_OK;
    }
    GstCaps *caps = gst_sample_get_caps(sample);
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    QImage image;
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
                    std::memcpy(image.scanLine(y), source + static_cast<size_t>(y) * static_cast<size_t>(stride),
                                static_cast<size_t>(width) * 4);
                }
            }
            gst_video_frame_unmap(&frame);
        }
    }
    gst_sample_unref(sample);
    if (!image.isNull() && engine->acceptVideo_.load()) {
        QMetaObject::invokeMethod(engine, [engine, image] {
            if (engine->acceptVideo_.load()) {
                emit engine->videoFrameReady(image);
            }
        }, Qt::QueuedConnection);
    }
    return GST_FLOW_OK;
}

GstElement *appVideoSink(PlaybackEngine *engine)
{
    GstElement *convert = gst_element_factory_make("videoconvert", "lmp-vconvert");
    GstElement *appsink = gst_element_factory_make("appsink", "lmp-frames");
    if (!convert || !appsink) {
        if (convert) {
            gst_object_unref(convert);
        }
        if (appsink) {
            gst_object_unref(appsink);
        }
        return nullptr;
    }
    GstElement *bin = gst_bin_new("lmp-video-frames");
    gst_bin_add_many(GST_BIN(bin), convert, appsink, nullptr);
    if (!gst_element_link(convert, appsink)) {
        gst_object_unref(bin);
        return nullptr;
    }
    GstPad *pad = gst_element_get_static_pad(convert, "sink");
    gst_element_add_pad(bin, gst_ghost_pad_new("sink", pad));
    gst_object_unref(pad);
    GstCaps *caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "BGRA", nullptr);
    g_object_set(appsink, "caps", caps, "emit-signals", TRUE, "sync", TRUE, "max-buffers", 1, "drop", TRUE, nullptr);
    gst_caps_unref(caps);
    g_signal_connect(appsink, "new-sample", G_CALLBACK(deliverVideoSample), engine);
    return bin;
}

PlaybackEngine::PlaybackEngine(QObject *parent)
    : QObject(parent)
    , impl_(new Impl)
{
}

PlaybackEngine::~PlaybackEngine()
{
    acceptVideo_.store(false);
    if (impl_->playbin) {
        gst_element_set_state(impl_->playbin, GST_STATE_NULL);
        gst_object_unref(impl_->playbin);
    }
    delete impl_;
}

void PlaybackEngine::ensurePipeline()
{
    if (impl_->ready) {
        return;
    }
    impl_->ready = true;
    GError *gstError = nullptr;
    if (!gst_init_check(nullptr, nullptr, &gstError)) {
        const QString text = gstError ? QString::fromUtf8(gstError->message) : QStringLiteral("GStreamer failed to initialize.");
        if (gstError) {
            g_error_free(gstError);
        }
        emit errorOccurred(text + QStringLiteral(" Showing the visualizer instead."));
        return;
    }
    impl_->playbin = gst_element_factory_make("playbin", "lmp-playbin");
    if (!impl_->playbin) {
        emit errorOccurred(QStringLiteral("GStreamer playbin is not available."));
        return;
    }
    GstElement *spectrum = gst_element_factory_make("spectrum", "lmp-spectrum");
    GstElement *level = impl_->volumeLeveling ? gst_element_factory_make("rgvolume", "lmp-level") : nullptr;
    if (level && spectrum) {
        GstElement *bin = gst_bin_new("lmp-audio");
        gst_bin_add_many(GST_BIN(bin), level, spectrum, nullptr);
        gst_element_link(level, spectrum);
        GstPad *sink = gst_element_get_static_pad(level, "sink");
        GstPad *src = gst_element_get_static_pad(spectrum, "src");
        gst_element_add_pad(bin, gst_ghost_pad_new("sink", sink));
        gst_element_add_pad(bin, gst_ghost_pad_new("src", src));
        gst_object_unref(sink);
        gst_object_unref(src);
        g_object_set(spectrum, "bands", 64, "threshold", -80, "interval", static_cast<guint64>(80 * GST_MSECOND),
                     "post-messages", TRUE, "message-magnitude", TRUE, nullptr);
        g_object_set(impl_->playbin, "audio-filter", bin, nullptr);
        gst_object_unref(bin);
    } else if (spectrum) {
        g_object_set(spectrum, "bands", 64, "threshold", -80, "interval", static_cast<guint64>(80 * GST_MSECOND),
                     "post-messages", TRUE, "message-magnitude", TRUE, nullptr);
        g_object_set(impl_->playbin, "audio-filter", spectrum, nullptr);
        gst_object_unref(spectrum);
    }
    if (level && !spectrum) {
        gst_object_unref(level);
    }
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(impl_->playbin), "gapless")) {
        g_object_set(impl_->playbin, "gapless", impl_->gapless, nullptr);
    }
    if (!impl_->outputDevice.trimmed().isEmpty()) {
        GError *error = nullptr;
        GstElement *sink = gst_parse_launch(impl_->outputDevice.toUtf8().constData(), &error);
        if (sink && !error) {
            g_object_set(impl_->playbin, "audio-sink", sink, nullptr);
        } else if (error) {
            emit errorOccurred(QString::fromUtf8(error->message));
            g_error_free(error);
        }
    }
    applyVolume();
    useFakeVideo(impl_->playbin);
    auto *busTimer = new QTimer(this);
    connect(busTimer, &QTimer::timeout, this, &PlaybackEngine::pollBus);
    busTimer->start(40);
    auto *positionTimer = new QTimer(this);
    connect(positionTimer, &QTimer::timeout, this, &PlaybackEngine::pollPosition);
    positionTimer->start(200);
}

void PlaybackEngine::applyVolume()
{
    if (!impl_->playbin) {
        return;
    }
    const double value = impl_->muted ? 0.0 : qBound(0, impl_->volume, 100) / 100.0;
    g_object_set(impl_->playbin, "volume", value, nullptr);
}

void PlaybackEngine::setState(int state)
{
    if (impl_->state == state) {
        return;
    }
    impl_->state = state;
    emit stateChanged(state);
}

void PlaybackEngine::playFile(const QString &path)
{
    ensurePipeline();
    if (!impl_->playbin) {
        return;
    }
    impl_->path = path;
    acceptVideo_.store(false);
    gst_element_set_state(impl_->playbin, GST_STATE_NULL);
    useFakeVideo(impl_->playbin);
    const QByteArray uri = QUrl::fromLocalFile(path).toEncoded();
    g_object_set(impl_->playbin, "uri", uri.constData(), nullptr);
    applyVolume();
    gst_element_set_state(impl_->playbin, GST_STATE_PLAYING);
    setState(1);
    if (impl_->fadeTimer) {
        impl_->fadeTimer->stop();
    }
    if (impl_->fadeInMs > 0 && !impl_->muted) {
        const int target = impl_->volume;
        impl_->fadeStep = 0;
        const int steps = qMax(1, impl_->fadeInMs / 50);
        g_object_set(impl_->playbin, "volume", 0.0, nullptr);
        if (!impl_->fadeTimer) {
            impl_->fadeTimer = new QTimer(this);
        }
        impl_->fadeTimer->disconnect();
        connect(impl_->fadeTimer, &QTimer::timeout, this, [this, target, steps] {
            ++impl_->fadeStep;
            const double value = impl_->fadeStep >= steps ? target / 100.0 : (target / 100.0) * impl_->fadeStep / steps;
            if (impl_->playbin) {
                g_object_set(impl_->playbin, "volume", value, nullptr);
            }
            if (impl_->fadeStep >= steps && impl_->fadeTimer) {
                impl_->fadeTimer->stop();
            }
        });
        impl_->fadeTimer->start(50);
    }
}

void PlaybackEngine::playVideo(const QString &path)
{
    ensurePipeline();
    if (!impl_->playbin) {
        return;
    }
    acceptVideo_.store(false);
    gst_element_set_state(impl_->playbin, GST_STATE_NULL);
    GstElement *sink = appVideoSink(this);
    if (!sink) {
        useFakeVideo(impl_->playbin);
        qWarning("appsink is unavailable, so video is not drawn into Now Playing. Showing the visualizer instead.");
        emit errorOccurred(QStringLiteral("Video playback is unavailable. Showing the visualizer instead."));
        setState(0);
        return;
    }
    g_object_set(impl_->playbin, "video-sink", sink, nullptr);
    gst_object_unref(sink);
    setPlayFlags(impl_->playbin, true);
    acceptVideo_.store(true);
    impl_->path = path;
    const QByteArray uri = QUrl::fromLocalFile(path).toEncoded();
    g_object_set(impl_->playbin, "uri", uri.constData(), nullptr);
    applyVolume();
    const GstStateChangeReturn result = gst_element_set_state(impl_->playbin, GST_STATE_PLAYING);
    if (result == GST_STATE_CHANGE_FAILURE) {
        qWarning("Could not start video %s. Showing the visualizer instead.", qPrintable(path));
        acceptVideo_.store(false);
        useFakeVideo(impl_->playbin);
        emit errorOccurred(QStringLiteral("The video could not be started. Showing the visualizer instead."));
        setState(0);
        return;
    }
    setState(1);
}

void PlaybackEngine::pause()
{
    if (!impl_->playbin || impl_->state != 1) {
        return;
    }
    gst_element_set_state(impl_->playbin, GST_STATE_PAUSED);
    setState(2);
}

void PlaybackEngine::resume()
{
    if (!impl_->playbin || impl_->state != 2) {
        return;
    }
    gst_element_set_state(impl_->playbin, GST_STATE_PLAYING);
    setState(1);
}

void PlaybackEngine::toggle()
{
    if (impl_->state == 1) {
        pause();
    } else if (impl_->state == 2) {
        resume();
    }
}

void PlaybackEngine::stop()
{
    acceptVideo_.store(false);
    if (impl_->playbin) {
        gst_element_set_state(impl_->playbin, GST_STATE_NULL);
    }
    setState(0);
    emit positionChanged(0, 0);
}

void PlaybackEngine::seek(qint64 positionMs)
{
    if (!impl_->playbin || impl_->state == 0) {
        return;
    }
    gst_element_seek_simple(impl_->playbin, GST_FORMAT_TIME,
                            static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT),
                            positionMs * GST_MSECOND);
}

void PlaybackEngine::setGapless(bool enabled)
{
    impl_->gapless = enabled;
    if (impl_->playbin && g_object_class_find_property(G_OBJECT_GET_CLASS(impl_->playbin), "gapless")) {
        g_object_set(impl_->playbin, "gapless", enabled, nullptr);
    }
}

void PlaybackEngine::setFadeInMs(int ms)
{
    impl_->fadeInMs = qBound(0, ms, 15000);
}

void PlaybackEngine::setVolumeLeveling(bool enabled)
{
    impl_->volumeLeveling = enabled;
}

void PlaybackEngine::setOutputDevice(const QString &gstreamerSink)
{
    impl_->outputDevice = gstreamerSink.trimmed();
}

void PlaybackEngine::setVolume(int percent)
{
    impl_->volume = qBound(0, percent, 100);
    if (impl_->volume > 0) {
        impl_->muted = false;
    }
    applyVolume();
}

void PlaybackEngine::setMuted(bool muted)
{
    impl_->muted = muted;
    applyVolume();
}

bool PlaybackEngine::isPlaying() const
{
    return impl_->state == 1;
}

bool PlaybackEngine::isPaused() const
{
    return impl_->state == 2;
}

int PlaybackEngine::volume() const
{
    return impl_->volume;
}

bool PlaybackEngine::isMuted() const
{
    return impl_->muted;
}

void PlaybackEngine::pollBus()
{
    if (!impl_->playbin) {
        return;
    }
    GstBus *bus = gst_element_get_bus(impl_->playbin);
    while (GstMessage *message = gst_bus_pop(bus)) {
        switch (GST_MESSAGE_TYPE(message)) {
        case GST_MESSAGE_ERROR: {
            GError *error = nullptr;
            gst_message_parse_error(message, &error, nullptr);
            const QString text = error ? QString::fromUtf8(error->message) : QStringLiteral("Playback error");
            if (error) {
                g_error_free(error);
            }
            gst_element_set_state(impl_->playbin, GST_STATE_NULL);
            setState(0);
            emit errorOccurred(text);
            break;
        }
        case GST_MESSAGE_EOS:
            emit endOfStream();
            break;
        case GST_MESSAGE_ELEMENT: {
            const GstStructure *structure = gst_message_get_structure(message);
            if (!structure || !gst_structure_has_name(structure, "spectrum")) {
                break;
            }
            const GValue *magnitudes = gst_structure_get_value(structure, "magnitude");
            if (!magnitudes || !GST_VALUE_HOLDS_LIST(magnitudes)) {
                break;
            }
            const guint count = gst_value_list_get_size(magnitudes);
            QVector<float> values;
            values.reserve(static_cast<int>(count));
            for (guint i = 0; i < count; ++i) {
                const GValue *entry = gst_value_list_get_value(magnitudes, i);
                if (G_VALUE_HOLDS_FLOAT(entry)) {
                    values.append(g_value_get_float(entry));
                } else if (G_VALUE_HOLDS_DOUBLE(entry)) {
                    values.append(static_cast<float>(g_value_get_double(entry)));
                }
            }
            if (!values.isEmpty()) {
                emit spectrumUpdated(values);
            }
            break;
        }
        default:
            break;
        }
        gst_message_unref(message);
    }
    gst_object_unref(bus);
}

void PlaybackEngine::pollPosition()
{
    if (!impl_->playbin || impl_->state == 0) {
        return;
    }
    gint64 position = 0;
    gint64 duration = 0;
    const bool havePosition = gst_element_query_position(impl_->playbin, GST_FORMAT_TIME, &position);
    gst_element_query_duration(impl_->playbin, GST_FORMAT_TIME, &duration);
    if (havePosition) {
        emit positionChanged(position / GST_MSECOND, duration > 0 ? duration / GST_MSECOND : 0);
    }
}

} // namespace lmp
