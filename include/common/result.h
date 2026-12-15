#ifndef COMMON_RESULT_H
#define COMMON_RESULT_H
typedef enum {
  E_OK = 0, E_INVALID, E_NOT_FOUND, E_DENIED, E_IO, E_DB, E_PROVIDER, E_TIMEOUT, E_RATE_LIMIT,
  E_OVERLOADED, E_AUTH, E_CANCELLED, E_INTERNAL, E_UNSUPPORTED, E_CONFLICT
} err_code_t;
const char *err_name(err_code_t c);
/* errors where trying a different model can help */
int err_is_model_related(err_code_t c);
typedef struct { err_code_t code; char msg[256]; } result_t;
result_t result_ok(void);
result_t result_err(err_code_t code, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#endif
