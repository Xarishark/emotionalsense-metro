#include "linkdisc.h"
#include <string.h>

int metro_linkdisc_ce_dir(const char *data, char *out, size_t cap) {
    static const char tail[] = "/editions/bs_kr";
    size_t n = data ? strlen(data) : 0, t = sizeof tail - 1;
    while (n && (data[n - 1] == '/' || data[n - 1] == '\\')) n--;
    if (n <= t) return -1;
    for (size_t i = 0; i < t; i++) {
        const char c = data[n - t + i];
        if ((c == '\\' ? '/' : c) != tail[i]) return -1;
    }
    if (n - t + 1 > cap) return -1;
    memcpy(out, data, n - t);
    out[n - t] = '\0';
    return 0;
}
