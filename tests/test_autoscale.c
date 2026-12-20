#include "autoscale.h"

#include <stdio.h>

int main(void) {
    const int t[][4] = {   /* w, h, max, expected */
        { 480, 272, 8, 1 }, { 1280, 800, 8, 3 }, { 1920, 1080, 8, 4 }, { 2560, 1440, 8, 6 }, { 3840, 2160, 8, 8 },
        { 3440, 1440, 8, 6 }, { 3840, 2160, 4, 4 }, { 2400, 1080, 2, 2 }, { 0, 0, 8, 1 },
    };
    int bad = 0;
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        const int got = metro_scale_for(t[i][0], t[i][1], t[i][2]);
        if (got != t[i][3]) { printf("%dx%d max %d: %d, expected %d\n", t[i][0], t[i][1], t[i][2], got, t[i][3]); bad = 1; }
    }
    return bad;
}
