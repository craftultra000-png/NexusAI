#include "providers/pricing.h"
#include "protocol/json_codec.h"
#include "storage/database.h"
#include "storage/repository.h"

int pricing_get(const char *provider, const char *model, double *in, double *out) {
  cJSON *m = model_get(provider, model); if (!m) return 0;
  cJSON *caps = json_parse(json_str(m, "capabilities", NULL)); int ok = 0;
  if (caps && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(caps, "price_in")) && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(caps, "price_out"))) {
    *in = json_num(caps, "price_in", 0); *out = json_num(caps, "price_out", 0); ok = 1;
  }
  cJSON_Delete(caps); cJSON_Delete(m); return ok;
}
double pricing_task_cost(const char *task_id, int *unpriced) {
  cJSON *rows = db_query("SELECT provider, model, COALESCE(SUM(prompt_tokens),0) AS p, COALESCE(SUM(completion_tokens),0) AS c, COUNT(*) AS n FROM model_runs "
                         "WHERE task_id=? AND status IN ('completed','failed') GROUP BY provider, model", "s", task_id), *r;
  double total = 0; int un = 0;
  cJSON_ArrayForEach(r, rows) {
    double pin, pout;
    if (pricing_get(json_str(r, "provider", ""), json_str(r, "model", ""), &pin, &pout)) total += json_num(r, "p", 0) / 1e6 * pin + json_num(r, "c", 0) / 1e6 * pout;
    else if (json_num(r, "p", 0) + json_num(r, "c", 0) > 0) un += json_int(r, "n", 0);
  }
  cJSON_Delete(rows); if (unpriced) *unpriced = un; return total;
}
