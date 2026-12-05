// SPDX-License-Identifier: GPL-3.0-or-later
#include <gst/video/gstvideodecoder.h>
#include <gst/video/video.h>
#include <dav1d/dav1d.h>
#include <cstring>
#include <cerrno>

typedef struct { GstVideoDecoder parent; Dav1dContext *ctx; GstVideoCodecState *input; GstVideoInfo info; } LmpAv1;
typedef struct { GstVideoDecoderClass parent; } LmpAv1Class;
G_DEFINE_TYPE(LmpAv1, lmp_av1, GST_TYPE_VIDEO_DECODER)

static gboolean start(GstVideoDecoder *d) {
    auto *s = reinterpret_cast<LmpAv1*>(d);
    Dav1dSettings settings; dav1d_default_settings(&settings);
    settings.max_frame_delay = 1;
    return dav1d_open(&s->ctx, &settings) == 0;
}
static gboolean stop(GstVideoDecoder *d) {
    auto *s = reinterpret_cast<LmpAv1*>(d);
    if (s->ctx) dav1d_close(&s->ctx);
    if (s->input) { gst_video_codec_state_unref(s->input); s->input = nullptr; }
    gst_video_info_init(&s->info);
    return TRUE;
}
static gboolean flush(GstVideoDecoder *d) {
    auto *s = reinterpret_cast<LmpAv1*>(d);
    if (s->ctx) dav1d_flush(s->ctx);
    return TRUE;
}
static gboolean format(GstVideoDecoder *d, GstVideoCodecState *state) {
    auto *s = reinterpret_cast<LmpAv1*>(d);
    if (s->input) gst_video_codec_state_unref(s->input);
    s->input = gst_video_codec_state_ref(state);
    gst_video_info_init(&s->info);
    return TRUE;
}
static GstFlowReturn output(LmpAv1 *s, Dav1dPicture &p) {
    auto *d = GST_VIDEO_DECODER(s);
    GstVideoCodecFrame *f = gst_video_decoder_get_frame(d, static_cast<int>(p.m.timestamp));
    if (!f) return GST_FLOW_OK;
    GstVideoFormat fmt = GST_VIDEO_FORMAT_UNKNOWN;
    if (p.p.layout == DAV1D_PIXEL_LAYOUT_I420) {
        if (p.p.bpc == 8) fmt = GST_VIDEO_FORMAT_I420;
        if (p.p.bpc == 10) fmt = GST_VIDEO_FORMAT_I420_10LE;
        if (p.p.bpc == 12) fmt = GST_VIDEO_FORMAT_I420_12LE;
    } else if (p.p.layout == DAV1D_PIXEL_LAYOUT_I444) {
        if (p.p.bpc == 8) fmt = GST_VIDEO_FORMAT_Y444;
        if (p.p.bpc == 10) fmt = GST_VIDEO_FORMAT_Y444_10LE;
        if (p.p.bpc == 12) fmt = GST_VIDEO_FORMAT_Y444_12LE;
    } else if (p.p.layout == DAV1D_PIXEL_LAYOUT_I422) {
        if (p.p.bpc == 8) fmt = GST_VIDEO_FORMAT_Y42B;
        if (p.p.bpc == 10) fmt = GST_VIDEO_FORMAT_I422_10LE;
        if (p.p.bpc == 12) fmt = GST_VIDEO_FORMAT_I422_12LE;
    }
    if (fmt == GST_VIDEO_FORMAT_UNKNOWN) { gst_video_decoder_drop_frame(d,f); return GST_FLOW_NOT_NEGOTIATED; }
    if (GST_VIDEO_INFO_FORMAT(&s->info) != fmt || GST_VIDEO_INFO_WIDTH(&s->info) != p.p.w || GST_VIDEO_INFO_HEIGHT(&s->info) != p.p.h) {
        auto *state = gst_video_decoder_set_output_state(d, fmt, p.p.w, p.p.h, s->input);
        s->info = state->info;
        gst_video_codec_state_unref(state);
        if (!gst_video_decoder_negotiate(d)) { gst_video_decoder_drop_frame(d,f); return GST_FLOW_NOT_NEGOTIATED; }
    }
    auto ret = gst_video_decoder_allocate_output_frame(d,f);
    if (ret != GST_FLOW_OK) { gst_video_decoder_drop_frame(d,f); return ret; }
    GstVideoFrame v;
    if (!gst_video_frame_map(&v,&s->info,f->output_buffer,GST_MAP_WRITE)) { gst_video_decoder_drop_frame(d,f); return GST_FLOW_ERROR; }
    for (int i=0;i<3;++i) {
        const int h=GST_VIDEO_FRAME_COMP_HEIGHT(&v,i);
        const int bytes=GST_VIDEO_FRAME_COMP_WIDTH(&v,i)*(p.p.bpc>8?2:1);
        auto *dst=static_cast<unsigned char*>(GST_VIDEO_FRAME_PLANE_DATA(&v,i));
        auto *src=static_cast<const unsigned char*>(p.data[i]);
        for(int y=0;y<h;++y) std::memcpy(dst+y*GST_VIDEO_FRAME_PLANE_STRIDE(&v,i),src+y*p.stride[i?1:0],bytes);
    }
    gst_video_frame_unmap(&v);
    return gst_video_decoder_finish_frame(d,f);
}
static GstFlowReturn receive(LmpAv1 *s, bool *progress) {
    for (;;) {
        Dav1dPicture p{};
        int r=dav1d_get_picture(s->ctx,&p);
        if(r==DAV1D_ERR(EAGAIN)) return GST_FLOW_OK;
        if(r<0) return GST_FLOW_ERROR;
        *progress=true;
        auto ret=output(s,p); dav1d_picture_unref(&p);
        if(ret!=GST_FLOW_OK) return ret;
    }
}
static GstFlowReturn handle(GstVideoDecoder *d,GstVideoCodecFrame *f) {
    auto *s=reinterpret_cast<LmpAv1*>(d);
    GstMapInfo map;
    if(!gst_buffer_map(f->input_buffer,&map,GST_MAP_READ)) return gst_video_decoder_drop_frame(d,f);
    Dav1dData data{};
    auto *dst=dav1d_data_create(&data,map.size);
    if(dst) std::memcpy(dst,map.data,map.size);
    gst_buffer_unmap(f->input_buffer,&map);
    if(!dst) { gst_video_decoder_drop_frame(d,f); return GST_FLOW_ERROR; }
    data.m.timestamp=f->system_frame_number;
    gst_video_codec_frame_unref(f);
    while(data.sz) {
        int r=dav1d_send_data(s->ctx,&data);
        if(r<0 && r!=DAV1D_ERR(EAGAIN)) { dav1d_data_unref(&data); return GST_FLOW_ERROR; }
        bool progress=false;
        auto ret=receive(s,&progress);
        if(ret!=GST_FLOW_OK || (r==DAV1D_ERR(EAGAIN)&&!progress)) { dav1d_data_unref(&data); return ret==GST_FLOW_OK?GST_FLOW_ERROR:ret; }
    }
    dav1d_data_unref(&data);
    return GST_FLOW_OK;
}
static GstFlowReturn finish(GstVideoDecoder *d) { bool progress=false; return receive(reinterpret_cast<LmpAv1*>(d),&progress); }
static void lmp_av1_init(LmpAv1 *s) { gst_video_decoder_set_packetized(GST_VIDEO_DECODER(s),TRUE); gst_video_info_init(&s->info); }
static void lmp_av1_class_init(LmpAv1Class *klass) {
    auto *e=GST_ELEMENT_CLASS(klass); auto *d=GST_VIDEO_DECODER_CLASS(klass);
    gst_element_class_set_static_metadata(e,"LMP dav1d AV1 decoder","Codec/Decoder/Video","Decode AV1 using dav1d","Zwiegnet");
    static GstStaticPadTemplate sink=GST_STATIC_PAD_TEMPLATE("sink",GST_PAD_SINK,GST_PAD_ALWAYS,GST_STATIC_CAPS("video/x-av1, stream-format=(string)obu-stream, alignment=(string)tu"));
    static GstStaticPadTemplate src=GST_STATIC_PAD_TEMPLATE("src",GST_PAD_SRC,GST_PAD_ALWAYS,GST_STATIC_CAPS("video/x-raw, format=(string){I420,I420_10LE,I420_12LE,Y444,Y444_10LE,Y444_12LE,Y42B,I422_10LE,I422_12LE}"));
    gst_element_class_add_static_pad_template(e,&sink); gst_element_class_add_static_pad_template(e,&src);
    d->start=start; d->stop=stop; d->flush=flush; d->set_format=format; d->handle_frame=handle; d->finish=finish; d->drain=finish;
}
bool registerLmpAv1Decoder() {
    static const bool registered=gst_element_register(nullptr,"lmpdav1ddec",GST_RANK_PRIMARY+1,lmp_av1_get_type());
    return registered;
}
