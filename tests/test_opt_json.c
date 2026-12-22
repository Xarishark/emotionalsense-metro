/* launcher.json: what the dialog and the launcher write is read back as written (keymap keys may be \ " or non-ASCII). */
#include "../game/opt_json.h"

#undef NDEBUG   /* the calls under test are inside assert */
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    char out[64];
    remove("launcher.json");
    assert(es_json_set(".", "keymap", "cross=\\,circle=\"") == 0);
    assert(es_json_get(".", "keymap", out, sizeof out) && !strcmp(out, "cross=\\,circle=\""));
    FILE *f = fopen("launcher.json", "wb");
    fputs("{\"keymap\": \"cross=\\u00e7,l=\\u20ac\", \"p\": \"C:\\\\a\", \"n\": 3}", f);
    fclose(f);
    assert(es_json_get(".", "keymap", out, sizeof out) && !strcmp(out, "cross=\xC3\xA7,l=\xE2\x82\xAC"));
    assert(es_json_get(".", "p", out, sizeof out) && !strcmp(out, "C:\\a"));
    assert(es_json_get(".", "keymap", out, 8) && !strcmp(out, "cross="));   /* no half character */
    assert(es_json_get(".", "n", out, sizeof out) && !strcmp(out, "3"));
    remove("launcher.json");
    puts("opt_json: ok");
    return 0;
}
