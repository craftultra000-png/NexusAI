#ifndef SERVER_HTTP_TYPES_H
#define SERVER_HTTP_TYPES_H
#include <cjson/cJSON.h>
#include <stddef.h>
typedef struct {
  char method[8], path[512], query[1024], host[128], origin[160], cookie[700], token_hdr[100], content_type[100], upgrade[32], ws_key[64];
  char *body; size_t body_len; int fd;
} http_request_t;
typedef struct { int status; char ctype[64]; char *body; size_t len; char headers[600]; } http_response_t;
typedef int (*api_handler_fn)(const http_request_t *rq, char params[][96], http_response_t *rs);
void resp_json(http_response_t *rs, int status, cJSON *j);   /* takes ownership of j */
void resp_error(http_response_t *rs, int status, const char *code, const char *msg);
void resp_ok(http_response_t *rs);
int query_param(const http_request_t *rq, const char *key, char *out, size_t n);
cJSON *body_json(const http_request_t *rq);                  /* NULL unless the body is a JSON object */
/* routing */
int api_route(const http_request_t *rq, http_response_t *rs);   /* 1 handled, 0 no such route */
/* handlers (one table in api_router.c) */
#define H(n) int n(const http_request_t *rq, char params[][96], http_response_t *rs)
H(h_session); H(h_session_rotate); H(h_health); H(h_metrics); H(h_settings_get); H(h_settings_put); H(h_events); H(h_shutdown); H(h_tools); H(h_workspace);
H(h_conv_list); H(h_conv_create); H(h_conv_get); H(h_conv_export); H(h_conv_rename); H(h_conv_delete); H(h_send_message); H(h_send_message_conv);
H(h_task_get); H(h_task_stop); H(h_task_continue); H(h_task_resume); H(h_task_outcome); H(h_task_events); H(h_task_comparison);
H(h_tool_call_get);
H(h_providers); H(h_provider_key_put); H(h_provider_key_delete); H(h_provider_discover); H(h_model_add); H(h_model_update); H(h_model_delete); H(h_model_test);
H(h_approvals); H(h_approval_decide);
#endif
