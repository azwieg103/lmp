// SPDX-License-Identifier: GPL-3.0-or-later

#include "PlaybackEngine.h"

#include <QTimer>
#include <QUrl>

#include <gst/gst.h>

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

PlaybackEngine::PlaybackEngine(QObject *parent)
    : QObject(parent)
    , impl_(new Impl)
{
}

PlaybackEngine::~PlaybackEngine()
{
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
    gst_init(nullptr, nullptr);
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
    gst_element_set_state(impl_->playbin, GST_STATE_NULL);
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
