#ifndef PROVIDERS_OPENAI_COMPAT_H
#define PROVIDERS_OPENAI_COMPAT_H
#include "providers/provider.h"
int openai_generate(const provider_cfg_t *cfg, const char *key, const preq_t *rq, presp_t *rs);
int openai_discover(const provider_cfg_t *cfg, const char *key, cJSON **out, char *err, size_t en);
#endif
