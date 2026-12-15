#ifndef RESEARCH_H
#define RESEARCH_H
#include "common/cancel.h"
#include <cjson/cJSON.h>
#include <stddef.h>
typedef struct { char title[256], url[512], snippet[1024], publisher[128], published[40]; } search_hit_t;
typedef struct { char name[32], type[16], url[256], key_env[64]; int enabled; } search_cfg_t;
typedef int (*search_fn)(const search_cfg_t *cfg, const char *query, search_hit_t *out, int max, cancel_t *c, char *err, size_t en);
extern int search_searxng(const search_cfg_t *, const char *, search_hit_t *, int, cancel_t *, char *, size_t);
extern int search_rustxng(const search_cfg_t *, const char *, search_hit_t *, int, cancel_t *, char *, size_t);
extern int search_brave(const search_cfg_t *, const char *, search_hit_t *, int, cancel_t *, char *, size_t);
extern int search_ddg_html(const search_cfg_t *, const char *, search_hit_t *, int, cancel_t *, char *, size_t);

typedef struct { int needs; char kind[16]; char reason[256]; } research_decision_t;
int research_config_load(void);
/* mode: 0 auto, 1 force on, 2 force off. The engine decides; the decision and reason are recorded. */
research_decision_t research_classify(const char *prompt, int mode);
int research_search_once(const char *query, search_hit_t *out, int max, cancel_t *c, char *adapter_out, size_t an, char *err, size_t en);
/* runs queries, stores sources for the task, returns the context block to hand to every model */
int research_run(const char *task_id, const char *prompt, const char *qprovider, const char *qmodel, cancel_t *cancel, char **context_out,
                 int *n_sources, cJSON **queries_out, char *adapter_out /* 32 */, char *err, size_t en);
char *url_encode(const char *s);
char *html_to_text(const char *html, size_t max_chars);
char *research_context_from_db(const char *task_id);
#endif
