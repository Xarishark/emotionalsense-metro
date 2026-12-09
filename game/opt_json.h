/* Read-change-write of one string key of <root>/launcher.json. */
#ifndef ES_OPT_JSON_H
#define ES_OPT_JSON_H

int es_json_set(const char *root, const char *key, const char *value);
int es_json_get(const char *root, const char *key, char *out, int outsz);

#endif
