/* emotionalsense-metro -- H.264/AVC access-unit decoder (libavcodec). */

#include "avc_dec.h"
#include "avc_csc.h"

#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>

#include <stdlib.h>
#include <string.h>

struct avc_dec {
    AVCodecContext *ctx;
    AVPacket *pkt;
    AVFrame *frm;
    AVFrame *last;
    int have;
    uint64_t serial;
    uint32_t *memo;
    size_t memo_cap;
    uint64_t memo_serial;
    int memo_x, memo_y, memo_w, memo_h;
};

avc_dec *avc_open(void) {
    const AVCodec *c = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!c) return NULL;
    avc_dec *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->ctx = avcodec_alloc_context3(c);
    d->pkt = av_packet_alloc();
    d->frm = av_frame_alloc();
    d->last = av_frame_alloc();
    if (!d->ctx || !d->pkt || !d->frm || !d->last) { avc_close(d); return NULL; }
    d->ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    d->ctx->thread_type = FF_THREAD_SLICE;
    d->ctx->thread_count = 4;
    if (avcodec_open2(d->ctx, c, NULL) < 0) { avc_close(d); return NULL; }
    return d;
}

int avc_decode(avc_dec *d, const uint8_t *au, int size) {
    if (!d || size <= 0) return -1;
    if (av_new_packet(d->pkt, size) < 0) return -1;
    memcpy(d->pkt->data, au, (size_t)size);
    int rc = avcodec_send_packet(d->ctx, d->pkt);
    av_packet_unref(d->pkt);
    if (rc < 0) return -1;
    int got = 0;
    while (avcodec_receive_frame(d->ctx, d->frm) >= 0) {
        av_frame_unref(d->last);
        av_frame_move_ref(d->last, d->frm);
        d->have = got = 1;
        d->serial++;
    }
    return got;
}

void avc_flush(avc_dec *d) {
    if (d && d->ctx) avcodec_flush_buffers(d->ctx);
}

int avc_convert(avc_dec *d, uint32_t *dst, int stride_px, int x0, int y0, int w, int h) {
    if (!d || !d->have || !dst) return -1;
    const AVFrame *f = d->last;
    const int planar420 = f->format == AV_PIX_FMT_YUV420P || f->format == AV_PIX_FMT_YUVJ420P;
    const int full = f->format == AV_PIX_FMT_YUVJ420P;
    if (w <= 0 || h <= 0) return 0;
    const size_t px = (size_t)w * (size_t)h;
    if (d->memo && d->memo_serial == d->serial && d->memo_x == x0 && d->memo_y == y0 &&
        d->memo_w == w && d->memo_h == h) {
        for (int j = 0; j < h; j++)
            memcpy(dst + (size_t)j * (size_t)stride_px, d->memo + (size_t)j * (size_t)w, (size_t)w * 4u);
        return 0;
    }
    if (px > d->memo_cap) {
        uint32_t *n = (uint32_t *)realloc(d->memo, px * 4u);
        if (!n) {
            d->memo_serial = 0;
            avc_csc_420(planar420 ? f->data[0] : NULL, f->linesize[0], f->data[1], f->linesize[1],
                        f->data[2], f->linesize[2], f->width, f->height, full, dst, stride_px, x0, y0, w, h);
            return 0;
        }
        d->memo = n;
        d->memo_cap = px;
    }
    avc_csc_420(planar420 ? f->data[0] : NULL, f->linesize[0], f->data[1], f->linesize[1],
                f->data[2], f->linesize[2], f->width, f->height, full, d->memo, w, x0, y0, w, h);
    d->memo_serial = d->serial; d->memo_x = x0; d->memo_y = y0; d->memo_w = w; d->memo_h = h;
    for (int j = 0; j < h; j++)
        memcpy(dst + (size_t)j * (size_t)stride_px, d->memo + (size_t)j * (size_t)w, (size_t)w * 4u);
    return 0;
}

int avc_width(const avc_dec *d)  { return d && d->have ? d->last->width : 0; }
int avc_height(const avc_dec *d) { return d && d->have ? d->last->height : 0; }

void avc_close(avc_dec *d) {
    if (!d) return;
    if (d->ctx) avcodec_free_context(&d->ctx);
    if (d->pkt) av_packet_free(&d->pkt);
    if (d->frm) av_frame_free(&d->frm);
    if (d->last) av_frame_free(&d->last);
    free(d->memo);
    free(d);
}
