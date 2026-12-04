// SPDX-License-Identifier: GPL-3.0-or-later

#include "PlaybackEngine.h"

#include "Session.h"
#include "Volume.h"

#include <QFileInfo>
#include <QImage>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <cstring>

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/video-frame.h>

namespace lmp {
namespace {

void setPlayFlags(GstElement *playbin, bool video)
{
    gint flags = 0;
    g_object_get(playbin, "flags", &flags, nullptr);
    constexpr int kVideo = 1 << 0;
    constexpr int kAudio = 1 << 1;
    constexpr int kVis = 1 << 3;
    constexpr int kNativeVideo = 1 << 6;
    flags = video ? (flags | kVideo) : (flags & ~kVideo);
    flags |= kAudio;
    flags &= ~kVis;
    flags &= ~kNativeVideo;
    flags &= ~(1 << 7); // GST_PLAY_FLAG_DOWNLOAD would spool the stream into a file.
    g_object_set(playbin, "flags", flags, nullptr);
}

bool haveFactory(const char *name)
{
    GstElementFactory *factory = gst_element_factory_find(name);
    if (!factory) {
        return false;
    }
    gst_object_unref(factory);
    return true;
}

bool assignElement(GstElement *playbin, const char *property, GstElement *element)
{
    if (!playbin || !element) {
        if (element) {
            gst_object_unref(element);
        }
        return false;
    }
    if (g_object_is_floating(G_OBJECT(element))) {
        gst_object_ref_sink(GST_OBJECT(element));
    }
    g_object_set(playbin, property, element, nullptr);
    gst_object_unref(element);
    return true;
}

void silenceVideo(GstElement *playbin)
{
    setPlayFlags(playbin, false);
    GstElement *fake = gst_element_factory_make("fakesink", "lmp-video-off");
    if (!fake) {
        qWarning("fakesink is missing. Audio still plays without a video branch.");
        return;
    }
    g_object_set(fake, "sync", FALSE, "silent", TRUE, nullptr);
    assignElement(playbin, "video-sink", fake);
}

bool attachAudioSink(GstElement *playbin, const QString &factory)
{
    if (factory.isEmpty() || videoSinkNeedsNativeWindow(factory)) {
        return false;
    }
    GstElement *sink = gst_element_factory_make(factory.toUtf8().constData(), "lmp-audio");
    if (!sink) {
        qWarning("Audio sink %s is not installed.", qPrintable(factory));
        return false;
    }
    if (factory == QLatin1String("fakesink") || factory == QLatin1String("autoaudiosink")) {
        g_object_set(sink, "sync", TRUE, nullptr);
    }
    qWarning("Using audio sink %s.", qPrintable(factory));
    return assignElement(playbin, "audio-sink", sink);
}

GstElement *makeVisualizer(bool leveling)
{
    if (!haveFactory("spectrum") || !haveFactory("audioconvert") || !haveFactory("audioresample")) {
        qWarning("The spectrum visualizer is missing. Audio continues without it.");
        return nullptr;
    }
    const bool level = leveling && haveFactory("rgvolume");
    // Downmix to stereo before the spectrum element. A 5.1 movie otherwise
    // fails to negotiate, and that error used to tear the video sink down.
    QString description = level
        ? QStringLiteral("rgvolume name=lmp-level ! audioconvert ! audioresample ! audio/x-raw,channels=2 ! spectrum name=lmp-spectrum")
        : QStringLiteral("audioconvert ! audioresample ! audio/x-raw,channels=2 ! spectrum name=lmp-spectrum");
    if (haveFactory("audiodynamic")) {
        description += QStringLiteral(" ! audiodynamic name=lmp-limit");
    } else if (haveFactory("rglimiter")) {
        description += QStringLiteral(" ! rglimiter name=lmp-limit");
    }
    GError *error = nullptr;
    GstElement *bin = gst_parse_bin_from_description(description.toUtf8().constData(), TRUE, &error);
    if (!bin || error) {
        qWarning("Visualizer was not attached (%s). Audio continues.",
                 error ? error->message : "could not build the audio filter");
        if (error) {
            g_error_free(error);
        }
        if (bin) {
            gst_object_unref(bin);
        }
        return nullptr;
    }
    if (GstElement *spectrum = gst_bin_get_by_name(GST_BIN(bin), "lmp-spectrum")) {
        g_object_set(spectrum, "bands", 64, "threshold", -80, "interval", static_cast<guint64>(80 * GST_MSECOND),
                     "post-messages", TRUE, "message-magnitude", TRUE, nullptr);
        gst_object_unref(spectrum);
    }
    if (GstElement *limit = gst_bin_get_by_name(GST_BIN(bin), "lmp-limit")) {
        if (g_object_class_find_property(G_OBJECT_GET_CLASS(limit), "mode")) {
            g_object_set(limit, "mode", 0, "characteristics", 1, "threshold", 0.9, "ratio", 1.0, nullptr);
        }
        gst_object_unref(limit);
    }
    return bin;
}

} // namespace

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
    QImage image;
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
            const int rowBytes = width * 4;
            const GstVideoFormat format = GST_VIDEO_INFO_FORMAT(&info);
            if (width > 0 && height > 0 && source && stride >= rowBytes
                && (format == GST_VIDEO_FORMAT_BGRA || format == GST_VIDEO_FORMAT_BGRx)) {
                image = QImage(width, height, QImage::Format_ARGB32);
                for (int y = 0; y < height; ++y) {
                    std::memcpy(image.scanLine(y), source + static_cast<size_t>(y) * static_cast<size_t>(stride),
                                static_cast<size_t>(rowBytes));
                    if (format == GST_VIDEO_FORMAT_BGRx) {
                        uchar *line = image.scanLine(y);
                        for (int x = 0; x < width; ++x) {
                            line[x * 4 + 3] = 255;
                        }
                    }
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

namespace {

bool audioOnlySuffix(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    const QStringList audio = {QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("ogg"),
                               QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("wav"),
                               QStringLiteral("wma"), QStringLiteral("aac"), QStringLiteral("m4a"),
                               QStringLiteral("aif"), QStringLiteral("aiff"), QStringLiteral("wv"),
                               QStringLiteral("ape")};
    return audio.contains(suffix);
}

GstElement *makeFrameSink(PlaybackEngine *engine)
{
    GError *error = nullptr;
    // videoscale keeps odd DVD sizes negotiable. The appsink copies BGRA into a
    // QImage, which is the path that works on both Wayland and X11.
    GstElement *bin = gst_parse_bin_from_description(
        "videoconvert name=lmp-vconvert ! videoscale ! appsink name=lmp-frames", TRUE, &error);
    if (!bin || error) {
        qWarning("Video frame sink was not built (%s).", error ? error->message : "missing videoconvert or appsink");
        if (error) {
            g_error_free(error);
        }
        if (bin) {
            gst_object_unref(bin);
        }
        return nullptr;
    }
    gst_element_set_name(bin, "lmp-video-frames");
    GstElement *appsink = gst_bin_get_by_name(GST_BIN(bin), "lmp-frames");
    if (!appsink) {
        gst_object_unref(bin);
        return nullptr;
    }
    GstCaps *caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "BGRA", nullptr);
    g_object_set(appsink, "caps", caps, "emit-signals", TRUE, "sync", TRUE, "max-buffers", 2, "drop", TRUE, nullptr);
    gst_caps_unref(caps);
    g_signal_connect(appsink, "new-sample", G_CALLBACK(deliverVideoSample), engine);
    gst_object_unref(appsink);
    return bin;
}

} // namespace

struct PlaybackEngine::Impl {
    GstElement *playbin = nullptr;
    bool ready = false;
    int volume = 80;
    double rate = 1.0;
    bool muted = false;
    int state = 0;
    bool broken = false;
    bool gapless = true;
    int fadeInMs = 0;
    bool volumeLeveling = false;
    bool visualizerOn = false;
    bool visualizerDropped = false;
    bool wantVideo = false;
    bool reportedVideo = false;
    int videoRetries = 0;
    bool videoGaveUp = false;
    bool recovering = false;
    int sinkCursor = 0;
    int fadeStep = 0;
    QStringList sinkNames;
    QString path;
    QString outputDevice;
    bool remote = false;
    QUrl streamUri;
    QByteArray streamAuthorization;
    QTimer *fadeTimer = nullptr;
};

PlaybackEngine::PlaybackEngine(QObject *parent)
    : QObject(parent)
    , impl_(new Impl)
{
}

PlaybackEngine::~PlaybackEngine()
{
    acceptVideo_.store(false);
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

void attachStreamHeaders(void *playbin, void *source, void *engine);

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
    impl_->sinkNames = preferredAudioSinks();
    const QString device = impl_->outputDevice.trimmed();
    if (!device.isEmpty() && !videoSinkNeedsNativeWindow(device)) {
        impl_->sinkNames.removeAll(device);
        impl_->sinkNames.prepend(device);
    }
    impl_->sinkCursor = 0;
    while (impl_->sinkCursor < impl_->sinkNames.size()
           && !attachAudioSink(impl_->playbin, impl_->sinkNames.at(impl_->sinkCursor))) {
        ++impl_->sinkCursor;
    }
    silenceVideo(impl_->playbin);
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(impl_->playbin), "gapless")) {
        g_object_set(impl_->playbin, "gapless", impl_->gapless, nullptr);
    }
    g_signal_connect(impl_->playbin, "source-setup", G_CALLBACK(attachStreamHeaders), this);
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
    const double value = impl_->muted ? 0.0 : playbackGainForPercent(impl_->volume);
    g_object_set(impl_->playbin, "volume", value, nullptr);
    GstElement *filter = nullptr;
    g_object_get(impl_->playbin, "audio-filter", &filter, nullptr);
    if (filter && GST_IS_BIN(filter)) {
        if (GstElement *limit = gst_bin_get_by_name(GST_BIN(filter), "lmp-limit")) {
            const bool boost = !impl_->muted && impl_->volume > 100;
            if (g_object_class_find_property(G_OBJECT_GET_CLASS(limit), "ratio")) {
                g_object_set(limit, "ratio", boost ? 20.0 : 1.0, "threshold", 0.9, nullptr);
            } else if (g_object_class_find_property(G_OBJECT_GET_CLASS(limit), "enabled")) {
                g_object_set(limit, "enabled", boost, nullptr);
            }
            gst_object_unref(limit);
        }
    }
    if (filter) {
        gst_object_unref(filter);
    }
}

void PlaybackEngine::setState(int state)
{
    if (impl_->state == state) {
        return;
    }
    impl_->state = state;
    emit stateChanged(state);
}

void PlaybackEngine::restartAudio()
{
    if (!impl_->playbin || impl_->broken) {
        return;
    }
    impl_->recovering = true;
    const GstStateChangeReturn cleared = gst_element_set_state(impl_->playbin, GST_STATE_NULL);
    if (GstBus *bus = gst_element_get_bus(impl_->playbin)) {
        gst_bus_set_flushing(bus, TRUE);
        gst_bus_set_flushing(bus, FALSE);
        gst_object_unref(bus);
    }
    if (cleared == GST_STATE_CHANGE_FAILURE) {
        impl_->recovering = false;
        impl_->broken = true;
        setState(0);
        qWarning("Playback could not be reset. Leaving the pipeline alone so the process stays up.");
        emit errorOccurred(QStringLiteral("Playback could not start. Showing the visualizer instead."));
        return;
    }
    g_object_set(impl_->playbin, "audio-filter", nullptr, nullptr);
    impl_->visualizerOn = false;
    if (!impl_->wantVideo) {
        acceptVideo_.store(false);
        silenceVideo(impl_->playbin);
    }
    if (!impl_->visualizerDropped) {
        if (GstElement *visualizer = makeVisualizer(impl_->volumeLeveling)) {
            impl_->visualizerOn = assignElement(impl_->playbin, "audio-filter", visualizer);
        }
    }
    const QByteArray uri = impl_->remote ? impl_->streamUri.toEncoded() : QUrl::fromLocalFile(impl_->path).toEncoded();
    g_object_set(impl_->playbin, "uri", uri.constData(), nullptr);
    applyVolume();
    const GstStateChangeReturn result = gst_element_set_state(impl_->playbin, GST_STATE_PLAYING);
    impl_->recovering = false;
    if (result == GST_STATE_CHANGE_FAILURE) {
        qWarning("Audio did not start. Trying again without the visualizer or with the next sink.");
        failOverAudio(QStringLiteral("Could not start playback"), QString());
        return;
    }
    setState(1);
}

void PlaybackEngine::failOverAudio(const QString &text, const QString &source)
{
    if (!impl_->playbin || impl_->broken || impl_->recovering) {
        return;
    }
    const bool videoSource = source.contains(QLatin1String("lmp-frame"))
        || source.contains(QLatin1String("lmp-vconvert"))
        || source.contains(QLatin1String("lmp-video"))
        || source.contains(QLatin1String("dec"), Qt::CaseInsensitive);
    // A spectrum or limiter negotiation error must not replace the picture
    // with the album-art panel. Drop the audio filter and keep the video sink.
    if (impl_->visualizerOn && !videoSource) {
        impl_->visualizerDropped = true;
        impl_->visualizerOn = false;
        qWarning("Visualizer disabled after a GStreamer error. Video stays attached.");
        restartAudio();
        return;
    }
    if (impl_->wantVideo && videoSource && impl_->videoRetries < 1) {
        ++impl_->videoRetries;
        qWarning("Video sink failed (%s). Attaching it again.", qPrintable(text));
        attachVideoSink();
        restartAudio();
        return;
    }
    if (impl_->wantVideo && videoSource && !impl_->videoGaveUp) {
        impl_->videoGaveUp = true;
        impl_->wantVideo = false;
        acceptVideo_.store(false);
        qWarning("Video will not be drawn (%s). Audio continues.", qPrintable(text));
        silenceVideo(impl_->playbin);
        restartAudio();
        return;
    }
    ++impl_->sinkCursor;
    while (impl_->sinkCursor < impl_->sinkNames.size()) {
        if (attachAudioSink(impl_->playbin, impl_->sinkNames.at(impl_->sinkCursor))) {
            qWarning("Trying audio sink %s.", qPrintable(impl_->sinkNames.at(impl_->sinkCursor)));
            restartAudio();
            return;
        }
        ++impl_->sinkCursor;
    }
    qWarning("%s", qPrintable(text));
    setState(0);
    emit errorOccurred(text + QStringLiteral(" Showing the visualizer instead."));
}

void attachStreamHeaders(void * /*playbin*/, void *source, void *engine)
{
    if (engine) {
        static_cast<PlaybackEngine *>(engine)->configureStreamSource(source);
    }
}

void PlaybackEngine::configureStreamSource(void *sourceElement)
{
    auto *source = static_cast<GstElement *>(sourceElement);
    if (!source || impl_->streamAuthorization.isEmpty()) {
        return;
    }
    if (!g_object_class_find_property(G_OBJECT_GET_CLASS(source), "extra-headers")) {
        return;
    }
    const QByteArray value = QByteArray("Bearer ") + impl_->streamAuthorization;
    GstStructure *headers = gst_structure_new("extra-headers", "Authorization", G_TYPE_STRING, value.constData(), nullptr);
    if (!headers) {
        return;
    }
    g_object_set(source, "extra-headers", headers, nullptr);
    gst_structure_free(headers);
}

bool PlaybackEngine::httpSourceAcceptsAuthorization() const
{
    GstElement *source = gst_element_factory_make("souphttpsrc", nullptr);
    if (!source) {
        return false;
    }
    const bool ok = g_object_class_find_property(G_OBJECT_GET_CLASS(source), "extra-headers") != nullptr;
    gst_object_unref(source);
    return ok;
}

void PlaybackEngine::playFile(const QString &path)
{
    impl_->remote = false;
    impl_->streamUri.clear();
    impl_->streamAuthorization.clear();
    if (impl_->broken) {
        impl_->playbin = nullptr;
        impl_->ready = false;
        impl_->broken = false;
    }
    impl_->path = path;
    impl_->wantVideo = false;
    impl_->videoRetries = 0;
    impl_->videoGaveUp = false;
    impl_->visualizerDropped = false;
    impl_->sinkCursor = 0;
    ensurePipeline();
    if (!impl_->playbin) {
        return;
    }
    if (!impl_->sinkNames.isEmpty()) {
        impl_->sinkCursor = 0;
        attachAudioSink(impl_->playbin, impl_->sinkNames.at(0));
    }
    acceptVideo_.store(false);
    if (!audioOnlySuffix(path)) {
        attachVideoSink();
    } else {
        silenceVideo(impl_->playbin);
    }
    restartAudio();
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
            const double full = playbackGainForPercent(target);
            const double value = impl_->fadeStep >= steps ? full : full * impl_->fadeStep / steps;
            if (impl_->playbin && !impl_->broken) {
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
    impl_->remote = false;
    impl_->streamUri.clear();
    impl_->streamAuthorization.clear();
    if (impl_->broken) {
        impl_->playbin = nullptr;
        impl_->ready = false;
        impl_->broken = false;
    }
    impl_->path = path;
    impl_->videoRetries = 0;
    impl_->videoGaveUp = false;
    impl_->visualizerDropped = false;
    impl_->sinkCursor = 0;
    ensurePipeline();
    if (!impl_->playbin) {
        return;
    }
    if (!impl_->sinkNames.isEmpty()) {
        impl_->sinkCursor = 0;
        attachAudioSink(impl_->playbin, impl_->sinkNames.at(0));
    }
    if (!attachVideoSink()) {
        qWarning("appsink is unavailable, so video is not drawn into Now Playing. Audio continues.");
    }
    restartAudio();
}

void PlaybackEngine::playStream(const QUrl &url, const QByteArray &bearerToken, bool video)
{
    if (impl_->broken) {
        impl_->playbin = nullptr;
        impl_->ready = false;
        impl_->broken = false;
    }
    impl_->remote = true;
    impl_->streamUri = url;
    impl_->streamAuthorization = bearerToken;
    impl_->path = url.toString();
    impl_->videoRetries = 0;
    impl_->videoGaveUp = false;
    impl_->visualizerDropped = false;
    impl_->sinkCursor = 0;
    ensurePipeline();
    if (!impl_->playbin) {
        return;
    }
    if (!impl_->sinkNames.isEmpty()) {
        impl_->sinkCursor = 0;
        attachAudioSink(impl_->playbin, impl_->sinkNames.at(0));
    }
    if (video) {
        if (!attachVideoSink()) {
            qWarning("appsink is unavailable, so video is not drawn into Now Playing. Audio continues.");
        }
    } else {
        impl_->wantVideo = false;
        acceptVideo_.store(false);
        silenceVideo(impl_->playbin);
    }
    restartAudio();
}

bool PlaybackEngine::attachVideoSink()
{
    acceptVideo_.store(false);
    impl_->wantVideo = false;
    if (!impl_->playbin) {
        return false;
    }
    if (GstElement *frames = makeFrameSink(this)) {
        if (assignElement(impl_->playbin, "video-sink", frames)) {
            setPlayFlags(impl_->playbin, true);
            acceptVideo_.store(true);
            impl_->wantVideo = true;
            return true;
        }
    }
    silenceVideo(impl_->playbin);
    return false;
}

bool PlaybackEngine::hasVideo() const
{
    return impl_->reportedVideo;
}

void PlaybackEngine::noteVideoStreams(bool allowClear)
{
    if (!impl_->playbin) {
        return;
    }
    int nVideo = 0;
    g_object_get(impl_->playbin, "n-video", &nVideo, nullptr);
    const bool has = nVideo > 0;
    if (has) {
        if (!impl_->reportedVideo) {
            impl_->reportedVideo = true;
            impl_->wantVideo = true;
            acceptVideo_.store(true);
            emit videoAvailabilityChanged(true);
        }
        return;
    }
    if (allowClear && impl_->reportedVideo) {
        impl_->reportedVideo = false;
        emit videoAvailabilityChanged(false);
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
    acceptVideo_.store(false);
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
    gst_element_seek(impl_->playbin, impl_->rate, GST_FORMAT_TIME,
                     static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE), GST_SEEK_TYPE_SET,
                     positionMs * GST_MSECOND, GST_SEEK_TYPE_NONE, GST_CLOCK_TIME_NONE);
}

void PlaybackEngine::seekFast(qint64 positionMs)
{
    if (!impl_->playbin || impl_->state == 0) {
        return;
    }
    gst_element_seek(impl_->playbin, impl_->rate, GST_FORMAT_TIME,
                     static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT), GST_SEEK_TYPE_SET,
                     qMax<qint64>(0, positionMs) * GST_MSECOND, GST_SEEK_TYPE_NONE, GST_CLOCK_TIME_NONE);
}

void PlaybackEngine::setPlaybackRate(double rate)
{
    impl_->rate = qBound(0.5, rate, 2.0);
    if (!impl_->playbin || impl_->state == 0) {
        return;
    }
    gint64 position = 0;
    gst_element_query_position(impl_->playbin, GST_FORMAT_TIME, &position);
    gst_element_seek(impl_->playbin, impl_->rate, GST_FORMAT_TIME,
                     static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE), GST_SEEK_TYPE_SET, position,
                     GST_SEEK_TYPE_NONE, GST_CLOCK_TIME_NONE);
}

double PlaybackEngine::playbackRate() const
{
    return impl_->rate;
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
    impl_->volume = qBound(0, percent, 200);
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
            QString sourceName;
            if (GST_MESSAGE_SRC(message)) {
                sourceName = QString::fromUtf8(GST_OBJECT_NAME(GST_MESSAGE_SRC(message)));
            }
            qWarning("%s (%s)", qPrintable(text), qPrintable(sourceName));
            if (impl_->recovering || impl_->broken) {
                break;
            }
            impl_->recovering = true;
            QTimer::singleShot(0, this, [this, text, sourceName] {
                if (impl_) {
                    impl_->recovering = false;
                }
                failOverAudio(text, sourceName);
            });
            break;
        }
        case GST_MESSAGE_ASYNC_DONE:
        case GST_MESSAGE_STREAM_COLLECTION:
            noteVideoStreams(true);
            break;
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
    noteVideoStreams(false);
}

} // namespace lmp
