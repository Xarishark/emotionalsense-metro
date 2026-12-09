/* emotionalsense-metro -- H.264/AVC access-unit decoder (libavcodec) with a built-in
 * YUV420 -> ABGR8888 converter, for sceMpeg video. */
#ifndef ES_AVC_DEC_H
#define ES_AVC_DEC_H

#include <stdint.h>

typedef struct avc_dec avc_dec;

avc_dec *avc_open(void);
int avc_decode(avc_dec *d, const uint8_t *au, int size);
void avc_flush(avc_dec *d);
int avc_convert(avc_dec *d, uint32_t *dst, int stride_px, int x, int y, int w, int h);
int avc_width(const avc_dec *d);
int avc_height(const avc_dec *d);
void avc_close(avc_dec *d);

#endif
