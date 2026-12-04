// SPDX-License-Identifier: GPL-3.0-or-later

#include "PlaybackEngine.h"

#include <QTimer>
#include <QUrl>

#include <gst/gst.h>

namespace {

// playbin's default video sink is autovideosink. On KDE that picks
// glimagesink, xvimagesink, or a Qt sink and asks for a window handle.
// Doing that before the Now Playing widget is realized, or on Wayland
// when the plugin is missing, aborts the process. The frame is drawn by
// NowPlayingView, so video is discarded.
void keepVideoOffTheWindow(GstElement *playbin)
{
    gint flags = 0;
    g_object_get(playbin, "flags", &flags, nullptr);
    constexpr int kPlayVideo = 1 << 0;
    constexpr int kPlayAudio = 1 << 1;
    constexpr int kPlayVis = 1 << 3;
    constexpr int kPlayNativeVideo = 1 << 6;
    flags &= ~kPlayVideo;
    flags &= ~kPlayVis;
    flags &= ~kPlayNativeVideo;
    flags |= kPlayAudio;
    g_object_set(playbin, "flags", flags, nullptr);

    GstElement *sink = gst_element_factory_make("fakesink", "lmp-video-fallback");
    if (!sink) {
        qWarning("fakesink is missing. Video flags were cleared so glimagesink, xvimagesink, and Qt sinks are not created.");
        return;
    }
    g_object_set(sink, "sync", FALSE, "silent", TRUE, nullptr);
    g_object_set(playbin, "video-sink", sink, nullptr);
    gst_object_unref(sink);

    // autoaudiosink can hand playsink a null element when every device
    // probe fails, and playsink then trips GStreamer assertions. A real
    // PulseAudio or ALSA sink reports that failure on the bus instead.
    GstElement *audio = gst_element_factory_make("pulsesink", "lmp-audio");
    if (!audio) {
        audio = gst_element_factory_make("alsasink", "lmp-audio");
    }
    if (!audio) {
        audio = gst_element_factory_make("fakesink", "lmp-audio");
        if (audio) {
            g_object_set(audio, "sync", TRUE, "silent", TRUE, nullptr);
        }
        qWarning("No PulseAudio or ALSA output is available. Showing the visualizer instead.");
    }
    if (audio) {
        g_object_set(playbin, "audio-sink", audio, nullptr);
        gst_object_unref(audio);
    }
    qWarning("Now Playing is using the visualizer. A windowed video sink was not attached.");
}

} // namespace

namespace lmp {

struct PlaybackEngine::Impl {
    GstElement *playbin = nullptr;
    bool ready = false;
    int volume = 80;
    bool muted = false;
    int state = 0;
    bool broken = false;
    QString path;
};

PlaybackEngine::PlaybackEngine(QObject *parent)
    : QObject(parent)
    , impl_(new Impl)
{
}

PlaybackEngine::~PlaybackEngine()
{
    if (impl_->playbin && !impl_->broken) {
        gst_element_set_state(impl_->playbin, GST_STATE_NULL);
        gst_object_unref(impl_->playbin);
    } else if (impl_->playbin) {
        // Activation failed inside playsink, which leaves a null child.
        // Unreffing that pipeline asserts. Drop the pointer and let process
        // exit reclaim it; the window stays on the visualizer.
        impl_->playbin = nullptr;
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
        const QString text = gstError ? QString::fromUtf8(gstError->message)
                                      : QStringLiteral("GStreamer failed to initialize.");
        if (gstError) {
            g_error_free(gstError);
        }
        qWarning("%s Showing the visualizer instead.", qPrintable(text));
        emit errorOccurred(text + QStringLiteral(" Showing the visualizer instead."));
        return;
    }
    impl_->playbin = gst_element_factory_make("playbin", "lmp-playbin");
    if (!impl_->playbin) {
        qWarning("GStreamer playbin is not available. Showing the visualizer instead.");
        emit errorOccurred(QStringLiteral("GStreamer playbin is not available. Showing the visualizer instead."));
        return;
    }
    keepVideoOffTheWindow(impl_->playbin);
    if (GstElement *spectrum = gst_element_factory_make("spectrum", "lmp-spectrum")) {
        g_object_set(spectrum, "bands", 64, "threshold", -80, "interval", static_cast<guint64>(80 * GST_MSECOND),
                     "post-messages", TRUE, "message-magnitude", TRUE, nullptr);
        g_object_set(impl_->playbin, "audio-filter", spectrum, nullptr);
        gst_object_unref(spectrum);
    }
    applyVolume();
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
    if (impl_->broken) {
        impl_->playbin = nullptr;
        impl_->ready = false;
        impl_->broken = false;
    }
    ensurePipeline();
    if (!impl_->playbin) {
        return;
    }
    impl_->path = path;
    gst_element_set_state(impl_->playbin, GST_STATE_NULL);
    const QByteArray uri = QUrl::fromLocalFile(path).toEncoded();
    g_object_set(impl_->playbin, "uri", uri.constData(), nullptr);
    applyVolume();
    const GstStateChangeReturn result = gst_element_set_state(impl_->playbin, GST_STATE_PLAYING);
    if (result == GST_STATE_CHANGE_FAILURE) {
        impl_->broken = true;
        qWarning("GStreamer could not start %s. Showing the visualizer instead.", qPrintable(path));
        setState(0);
        emit errorOccurred(QStringLiteral("Playback could not start. Showing the visualizer instead."));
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
    if (impl_->playbin && !impl_->broken) {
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
            QString text = error ? QString::fromUtf8(error->message) : QStringLiteral("Playback error");
            if (error) {
                g_error_free(error);
            }
            if (!text.contains(QStringLiteral("visualizer"), Qt::CaseInsensitive)) {
                text += QStringLiteral(" Showing the visualizer instead.");
            }
            qWarning("%s", qPrintable(text));
            if (!impl_->broken && impl_->playbin) {
                gst_element_set_state(impl_->playbin, GST_STATE_NULL);
            }
            impl_->broken = true;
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
