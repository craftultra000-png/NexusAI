#include "tools/tools_impl.h"
#include "common/ids.h"
#include "common/string_utils.h"
#include "permissions/policy_engine.h"
#include "protocol/json_codec.h"
#include "providers/http_client.h"
#include "observability/metrics.h"
#include "research/page_fetch.h"
#include "research/research.h"
#include "research/selenium_fetch.h"
#include <stdlib.h>
#include <string.h>

#define OPI(o) ((const op_info_t *)(o))
TOOL_FN(tool_web_search) {
  search_hit_t hits[8]; char err[300];
  int n = research_search_once(json_str(args, "query", ""), hits, 6, ctx->cancel, NULL, 0, err, sizeof err);
  if (n <= 0) return tool_fail(res, "search failed: %s", err); (void)op;
  sb_t b; sb_init(&b);
  for (int i = 0; i < n; i++) sb_appendf(&b, "[%d] %s\n%s\n%s\n\n", i + 1, hits[i].title, hits[i].url, hits[i].snippet);
  tool_ok(res, sb_take(&b)); return 0;
}
TOOL_FN(tool_fetch_url) {
  (void)args; page_fetch_result_t page;
  if (page_fetch_url(OPI(op)->target, 2u << 20, 25, ctx->cancel, &page) != 0) {
    if (page.state == PAGE_FETCH_REDIRECT) { long st = page.status; page_fetch_result_free(&page); return tool_fail(res, "redirected (HTTP %ld): retry with the final URL (https:// or www.)", st); }
    char message[240];
    if (page.detail[0]) snprintf(message, sizeof message, "%s: %s", page_fetch_state_name(page.state), page.detail);
    else if (page.status) snprintf(message, sizeof message, "%s (HTTP %ld)", page_fetch_state_name(page.state), page.status);
    else snprintf(message, sizeof message, "%s", page_fetch_state_name(page.state));
    page_fetch_result_free(&page); return tool_fail(res, "%s", message);
  }
  int html = page.body && (strcasestr(page.body, "<html") || strcasestr(page.body, "<!doctype html"));
  char *t = html ? html_to_text(page.body, (size_t)policy_max_output()) : str_truncate_dup(page.body ? page.body : "", (size_t)policy_max_output());
  page_fetch_result_free(&page); tool_ok(res, t); return 0;
}
TOOL_FN(tool_browser_open) {
  const char *url = OPI(op)->target; const char *action = json_str(args, "action", "open"); char detail[240] = ""; char *html = NULL; size_t length = 0;
  metric_add(M_PAGE_BROWSER_ATTEMPT, 1);
  int rc = selenium_browser_action(ctx->task_id ? ctx->task_id : "default", args, 1u << 20, 25, ctx->cancel, &html, &length, detail, sizeof detail);
  if (rc != 0) {
    metric_add(M_PAGE_BROWSER_FAIL, 1); metric_add(M_PAGE_FETCH_FAIL, 1);
    return tool_fail(res, "Chromium/Selenium browser failed: %s", detail[0] ? detail : "unknown error");
  }
  if (!strcmp(action, "close")) { metric_add(M_PAGE_BROWSER_OK, 1); metric_add(M_PAGE_FETCH_OK, 1); tool_ok(res, str_fmt("Chromium/Selenium session closed for %s", url)); return 0; }
  char *text = html_to_text(html ? html : "", (size_t)policy_max_output()); free(html);
  if (!text || !*text) {
    free(text); metric_add(M_PAGE_BROWSER_FAIL, 1); metric_add(M_PAGE_FETCH_FAIL, 1);
    return tool_fail(res, "Chromium/Selenium opened the page but found no readable text");
  }
  char *output = str_fmt("Rendered with Chromium/Selenium. Action: %s. URL: %s\n\n%s", action, url, text); free(text);
  if (!output) { metric_add(M_PAGE_BROWSER_FAIL, 1); metric_add(M_PAGE_FETCH_FAIL, 1); return tool_fail(res, "could not allocate browser result"); }
  metric_add(M_PAGE_BROWSER_OK, 1); metric_add(M_PAGE_FETCH_OK, 1); tool_ok(res, output); return 0;
}
TOOL_FN(tool_send_file) {
  size_t len; char *data = file_read_all(OPI(op)->target, &len, (size_t)policy_max_file());
  if (!data) return tool_fail(res, "cannot read file");
  char bnd[48]; char hex[17]; random_hex(hex, 8); snprintf(bnd, sizeof bnd, "----aip%s", hex);
  const char *field = json_str(args, "field", "file"), *name = strrchr(OPI(op)->target, '/'); name = name ? name + 1 : OPI(op)->target;
  sb_t b; sb_init(&b);
  const cJSON *fields = cJSON_GetObjectItemCaseSensitive(args, "fields"), *f;
  cJSON_ArrayForEach(f, fields) if (cJSON_IsString(f) && f->string) sb_appendf(&b, "--%s\r\nContent-Disposition: form-data; name=\"%s\"\r\n\r\n%s\r\n", bnd, f->string, f->valuestring);
  sb_appendf(&b, "--%s\r\nContent-Disposition: form-data; name=\"%s\"; filename=\"%s\"\r\nContent-Type: application/octet-stream\r\n\r\n", bnd, field, name);
  sb_appendn(&b, data, len); sb_appendf(&b, "\r\n--%s--\r\n", bnd); free(data);
  char ct[100]; snprintf(ct, sizeof ct, "Content-Type: multipart/form-data; boundary=%s", bnd); const char *hdr[] = {ct};
  http_req_t rq = {"POST", json_str(args, "url", ""), hdr, 1, b.d, b.n, 60, 10, 0, 4 << 20, ctx->cancel, 1}; http_resp_t h;
  int rc = http_perform(&rq, &h); sb_free(&b);
  if (rc != 0) return tool_fail(res, "upload failed: %s", h.curl_err);
  char *t = str_truncate_dup(h.body ? h.body : "", (size_t)policy_max_output()); long st = h.status; http_resp_free(&h);
  tool_ok(res, str_fmt("HTTP %ld\n%s", st, t)); free(t); return 0;
}
