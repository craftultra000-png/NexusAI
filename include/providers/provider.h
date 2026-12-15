#ifndef PROVIDERS_PROVIDER_H
#define PROVIDERS_PROVIDER_H
/* Provider contract. Engine code never talks to a vendor API directly. */
#include "common/cancel.h"
#include "common/result.h"
#include <cjson/cJSON.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

typedef struct { const char *role; const char *text; } pmsg_t; /* role: system | user | assistant */
typedef struct {
  const char *model; const pmsg_t *msgs; int n_msgs;
  double temperature; /* <0 = provider default */
  int max_tokens;     /* 0 = provider default */
  int json_mode;
  cancel_t *cancel;
  /* optional: told when the provider layer has to wait (rate window, Retry-After). wait_ms may be long. */
  void (*notify)(void *ctx, const char *kind, int wait_ms, const char *provider); void *notify_ctx;
} preq_t;
typedef struct {
  int ok; long http_status; err_code_t err; char error[512];
  char *text; int64_t prompt_tokens, completion_tokens, latency_ms; int attempts;
} presp_t;
void presp_free(presp_t *r);

#define MAX_EXTRA_HEADERS 4
typedef struct provider_cfg {
  char name[32], type[16], base_url[256], key_env[64];
  char label[48], logo[40], tier[12], note[200];   /* presentation only: display name, logo file (web/assets/logos/<logo>.png), free|trial|paid */
  int max_concurrency, min_interval_ms, timeout_s, retries, enabled;
  int rpm, tpm;                                  /* optional vendor limits: requests / tokens per minute (0 = unknown) */
  int64_t win_t[128]; int win_tok[128]; int win_n; /* sliding 60 s window of requests */
  char extra_headers[MAX_EXTRA_HEADERS][200]; int n_extra;
  pthread_mutex_t mu; pthread_cond_t cv; int inflight; int64_t last_start_ms;
} provider_cfg_t;

typedef struct {
  const char *type;
  int (*generate)(const provider_cfg_t *cfg, const char *key, const preq_t *req, presp_t *resp);
  int (*discover)(const provider_cfg_t *cfg, const char *key, cJSON **models_out, char *err, size_t errn);
} adapter_t;
extern const adapter_t ADAPTER_GEMINI, ADAPTER_OPENAI, ADAPTER_GROQ, ADAPTER_OPENROUTER;

/* registry */
int provider_registry_load(void);                 /* config/providers.json -> memory + DB */
provider_cfg_t *provider_find(const char *name);
int provider_count(void);
provider_cfg_t *provider_at(int i);
int provider_has_key(const char *name);
int provider_tpm(const char *name);               /* 0 when unknown */
cJSON *provider_list_json(void);                  /* providers + models + key_present (never the key) */
/* generate with key lookup, concurrency limit, retries and backoff. 0 on success */
int provider_generate(const char *provider, const preq_t *req, presp_t *resp);
int provider_discover(const char *provider, cJSON **models_out, char *err, size_t errn);
/* convenience for one system+user exchange */
int provider_simple(const char *provider, const char *model, const char *system, const char *user, int json_mode, cancel_t *cancel,
                    char **text_out, char *err, size_t errn);
#endif
