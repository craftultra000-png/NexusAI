#ifndef PROTO_VALIDATOR_H
#define PROTO_VALIDATOR_H
#include <cjson/cJSON.h>
#include <stddef.h>
int validate_name(const char *s, size_t max);                 /* provider-like names [a-z0-9_-] */
int validate_model_name(const char *s);                       /* model ids */
int validate_send_message(const cJSON *body, int max_models, char *err, size_t n);
int split_model_ref(const char *ref, char *prov, size_t pn, char *model, size_t mn); /* "prov/model" */
int validate_task_stop(const cJSON *body, char *scope, size_t scope_n, char *model_ref, size_t ref_n, char *err, size_t err_n);
#endif
