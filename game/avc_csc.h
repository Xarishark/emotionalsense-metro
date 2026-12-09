/* emotionalsense-metro -- YUV420 planar -> ABGR8888, the colour conversion of sceMpegAvcCsc. */
#ifndef ES_AVC_CSC_H
#define ES_AVC_CSC_H

#include <stdint.h>

void avc_csc_420(const uint8_t *py, int ys, const uint8_t *pu, int us, const uint8_t *pv, int vs,
                 int fw, int fh, int full, uint32_t *dst, int stride_px, int x0, int y0, int w, int h);

#endif
