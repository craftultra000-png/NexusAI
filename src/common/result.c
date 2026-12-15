#include "common/result.h"
#include <stdarg.h>
#include <stdio.h>
static const char *NAMES[] = {"ok", "invalid", "not_found", "denied", "io", "db", "provider", "timeout", "rate_limit",
                              "overloaded", "auth", "cancelled", "internal", "unsupported", "conflict"};
const char *err_name(err_code_t c) { return (c >= 0 && c <= E_CONFLICT) ? NAMES[c] : "unknown"; }
int err_is_model_related(err_code_t c) {
  return c == E_TIMEOUT || c == E_RATE_LIMIT || c == E_OVERLOADED || c == E_NOT_FOUND || c == E_PROVIDER;
}
result_t result_ok(void) { result_t r = {E_OK, {0}}; return r; }
result_t result_err(err_code_t code, const char *fmt, ...) {
  result_t r; r.code = code; va_list ap; va_start(ap, fmt); vsnprintf(r.msg, sizeof r.msg, fmt, ap); va_end(ap); return r;
}
