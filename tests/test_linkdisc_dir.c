/* The Clazziquai folder is found from the Black Square's, with either separator. */
#include "linkdisc.h"
#include <assert.h>
#include <string.h>

int main(void) {
    char ce[64];
    assert(!metro_linkdisc_ce_dir("/home/u/data/editions/bs_kr", ce, sizeof ce) && !strcmp(ce, "/home/u/data"));
    assert(!metro_linkdisc_ce_dir("C:\\data\\editions\\bs_kr\\", ce, sizeof ce) && !strcmp(ce, "C:\\data"));
    assert(metro_linkdisc_ce_dir("/home/u/data", ce, sizeof ce));
    assert(metro_linkdisc_ce_dir("/editions/bs_kr", ce, sizeof ce));
    assert(metro_linkdisc_ce_dir("/home/u/data/editions/bs_kr", ce, 4));
    return 0;
}
