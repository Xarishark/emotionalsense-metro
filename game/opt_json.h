/* Read-change-write of string or integer keys of <root>/launcher.json. */
#ifndef ES_OPT_JSON_H
#define ES_OPT_JSON_H

int es_json_set(const char *root, const char *key, const char *value);
int es_json_set_int(const char *root, const char *key, int value);
int es_json_get(const char *root, const char *key, char *out, int outsz);
int es_json_get_int(const char *root, const char *key, int *out);

#endif
