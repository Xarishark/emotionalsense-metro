/* launcher.json editing (flat JSON object). */
#include "opt_json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXF 65536
#define MAXK 128

typedef struct { char *k; char *v; } pair;

static char *dupn(const char *s, size_t n) {
    char *r = (char *)malloc(n + 1);
    if (r) { memcpy(r, s, n); r[n] = 0; }
    return r;
}

static const char *ws(const char *p) { while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++; return p; }

static const char *str_end(const char *p) {
    for (p++; *p; p++) {
        if (*p == '\\') { if (!p[1]) return NULL; p++; }
        else if (*p == '"') return p + 1;
        else if ((unsigned char)*p < 0x20) return NULL;
    }
    return NULL;
}

static int parse1(const char *s, pair *out) {
    int n = 0;
    s = ws(s);
    if (*s++ != '{') return -1;
    s = ws(s);
    if (*s == '}') return ws(s + 1)[0] ? -1 : 0;
    for (;;) {
        s = ws(s);
        if (*s != '"' || n >= MAXK) return -1;
        const char *e = str_end(s);
        if (!e) return -1;
        out[n].k = dupn(s, (size_t)(e - s));
        s = ws(e);
        if (*s++ != ':') return -1;
        s = ws(s);
        const char *ve;
        if (*s == '"') ve = str_end(s);
        else if (*s == '{' || *s == '[') {
            int depth = 0;
            ve = s;
            do {
                if (*ve == '"') { ve = str_end(ve); if (!ve) break; continue; }
                if (*ve == '{' || *ve == '[') depth++;
                else if (*ve == '}' || *ve == ']') depth--;
                ve++;
            } while (depth > 0 && *ve);
            if (ve && depth > 0) ve = NULL;
        } else {
            ve = s;
            while (*ve && strchr("+-.0123456789eEtruefalsn", *ve)) ve++;
            if (ve == s) ve = NULL;
        }
        if (!ve) return -1;
        out[n].v = dupn(s, (size_t)(ve - s));
        n++;
        s = ws(ve);
        if (*s == ',') { s++; continue; }
        if (*s == '}') return ws(s + 1)[0] ? -1 : n;
        return -1;
    }
}

/* A malformed file: the pairs already read are freed here, so no caller has to (out has MAXK entries at least). */
static int parse(const char *s, pair *out) {
    for (int i = 0; i < MAXK; i++) out[i].k = out[i].v = NULL;
    const int n = parse1(s, out);
    if (n < 0) for (int i = 0; i < MAXK; i++) { free(out[i].k); free(out[i].v); out[i].k = out[i].v = NULL; }
    return n;
}

static char *dupn_s(const char *s) { return dupn(s, strlen(s)); }

static char *slurp(const char *path, int *missing) {
    FILE *f = fopen(path, "rb");
    *missing = 0;
    if (!f) { *missing = 1; return NULL; }
    char *b = (char *)malloc(MAXF + 1);
    size_t n = b ? fread(b, 1, MAXF + 1, f) : 0;
    fclose(f);
    if (!b || n > MAXF) { free(b); return NULL; }
    b[n] = 0;
    return b;
}

static void path_of(const char *root, char *p, size_t n) { snprintf(p, n, "%s/launcher.json", root); }

int es_json_get(const char *root, const char *key, char *out, int outsz) {
    char path[1200];
    pair pr[MAXK];
    int miss, found = 0;
    out[0] = 0;
    path_of(root, path, sizeof path);
    char *b = slurp(path, &miss);
    if (!b) return 0;
    int n = parse(b, pr);
    char q[160];
    snprintf(q, sizeof q, "\"%s\"", key);
    for (int i = 0; i < n; i++) {
        if (!found && !strcmp(pr[i].k, q)) {
            if (pr[i].v[0] == '"') {
                int l = (int)strlen(pr[i].v) - 2;
                if (l >= outsz) l = outsz - 1;
                memcpy(out, pr[i].v + 1, (size_t)l);
                out[l] = 0;
                found = 1;
            } else if (pr[i].v[0] != '{' && pr[i].v[0] != '[') {
                snprintf(out, (size_t)outsz, "%s", pr[i].v);
                found = 1;
            }
        }
    }
    for (int i = 0; i < (n > 0 ? n : 0); i++) { free(pr[i].k); free(pr[i].v); }
    free(b);
    return found;
}

int es_json_get_int(const char *root, const char *key, int *out) {
    char buf[64], *end = NULL;
    if (!es_json_get(root, key, buf, (int)sizeof buf)) return 0;
    long v = strtol(buf, &end, 10);
    if (!buf[0] || *end != '\0') return 0;
    *out = (int)v;
    return 1;
}

static int json_set_raw(const char *root, const char *key, const char *raw_val) {
    char path[1200], tmp[1210];
    pair pr[MAXK + 1];
    int miss, n = 0, rc = -1;
    path_of(root, path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    char *b = slurp(path, &miss);
    if (b) { n = parse(b, pr); if (n < 0) { free(b); return -1; } }
    else if (!miss) return -1;
    char q[160];
    snprintf(q, sizeof q, "\"%s\"", key);
    int at = -1;
    for (int i = 0; i < n; i++) if (!strcmp(pr[i].k, q)) at = i;
    if (at >= 0) { free(pr[at].v); pr[at].v = dupn_s(raw_val); }
    else { pr[n].k = dupn_s(q); pr[n].v = dupn_s(raw_val); n++; }
    FILE *f = fopen(tmp, "wb");
    if (f) {
        fputs("{\n", f);
        for (int i = 0; i < n; i++) fprintf(f, " %s: %s%s\n", pr[i].k, pr[i].v, i + 1 < n ? "," : "");
        fputs("}", f);
        if (fclose(f) == 0) {
#ifdef _WIN32
            remove(path);
#endif
            rc = rename(tmp, path) == 0 ? 0 : -1;
        }
        if (rc) remove(tmp);
    }
    for (int i = 0; i < n; i++) { free(pr[i].k); free(pr[i].v); }
    free(b);
    return rc;
}

int es_json_set(const char *root, const char *key, const char *value) {
    char v[1100];
    size_t o = 0;
    v[o++] = '"';
    for (const char *c = value; *c && o < sizeof v - 3; c++) {
        if (*c == '"' || *c == '\\') v[o++] = '\\';
        v[o++] = *c;
    }
    v[o++] = '"';
    v[o] = 0;
    return json_set_raw(root, key, v);
}

int es_json_set_int(const char *root, const char *key, int value) {
    char v[32];
    snprintf(v, sizeof v, "%d", value);
    return json_set_raw(root, key, v);
}
