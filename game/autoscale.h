/* autoscale.h -- --internal-scale 0 (auto): the smallest whole scale of 480x272 that covers the screen, at most `max`. */
#pragma once

static inline int metro_scale_for(int w, int h, int max) {
    const int sw = (w + 479) / 480, sh = (h + 271) / 272;
    const int s = sw < sh ? sw : sh;
    return s < 1 ? 1 : s > max ? max : s;
}
