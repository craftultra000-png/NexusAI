#include "core/event_bus.h"
#include "common/time_utils.h"
#include "protocol/json_codec.h"
#include "protocol/protocol_message.h"
#include "storage/repository.h"
#include <pthread.h>
#include <stdlib.h>

#define MAX_SUBS 8
static struct { event_sub_fn fn; void *ctx; } g_subs[MAX_SUBS];
static int g_ns = 0;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;

void event_bus_init(void) {}
void event_subscribe(event_sub_fn fn, void *ctx) {
  pthread_mutex_lock(&g_mu); if (g_ns < MAX_SUBS) { g_subs[g_ns].fn = fn; g_subs[g_ns].ctx = ctx; g_ns++; } pthread_mutex_unlock(&g_mu);
}
int64_t event_publish(const char *task_id, const char *conv_id, const char *type, cJSON *payload) {
  if (!payload) payload = cJSON_CreateObject();
  char *pj = json_dump(payload);
  int64_t seq = event_add(task_id, conv_id, type, pj);
  free(pj);
  cJSON *env = proto_event(seq, type, task_id, conv_id, now_ms(), payload);
  char *line = json_dump(env); cJSON_Delete(env);
  pthread_mutex_lock(&g_mu);
  for (int i = 0; i < g_ns; i++) g_subs[i].fn(line, g_subs[i].ctx);
  pthread_mutex_unlock(&g_mu);
  free(line); return seq;
}
