#include "test_harness.h"
#include "collaboration/collab.h"
#include "core/task_state.h"
#include "common/cancel.h"
#include "protocol/request_validator.h"
#include "common/string_utils.h"
#include <stdlib.h>
#include <string.h>
int main(void) {
  CHECK(text_similarity("the gold price is rising because of rate cuts", "the gold price is rising because of rate cuts") > 0.99);
  CHECK(text_similarity("the gold price is rising because of rate cuts today", "bananas are yellow fruits that grow in warm climates") < 0.05);
  double s = text_similarity("the gold price is rising because of rate cuts and weak dollar", "the gold price is rising because of rate cuts and a weak dollar");
  CHECK(s > 0.4 && s < 0.99);
  CHECK(text_similarity("", "") > 0.99);
  CHECK(text_similarity("تحليل سعر الذهب اليوم يشير إلى صعود", "تحليل سعر الذهب اليوم يشير إلى صعود") > 0.99);
  CHECK(task_state_is_terminal("completed") && task_state_is_terminal("failed") && task_state_is_terminal("cancelled") && !task_state_is_terminal("interrupted"));
  CHECK(task_state_is_active("waiting_for_user") && task_state_is_active("waiting_for_approval") && !task_state_is_active("completed"));
  CHECK(task_state_can_resume("interrupted") && task_state_can_resume("failed") && !task_state_can_resume("completed") && !task_state_can_resume("running"));
  cancel_t c = {0}; CHECK(!cancel_requested(&c) && !cancel_is(&c)); cancel_set(&c); CHECK(cancel_requested(&c) && cancel_is(&c)); cancel_reset(&c); CHECK(!cancel_requested(&c));
  char scope[8], ref[96], err[120]; cJSON *body = cJSON_Parse("{\"scope\":\"model\",\"model_ref\":\"mock-gemini/alpha\"}");
  CHECK(validate_task_stop(body, scope, sizeof scope, ref, sizeof ref, err, sizeof err) == 0 && !strcmp(scope, "model") && !strcmp(ref, "mock-gemini/alpha")); cJSON_Delete(body);
  body = cJSON_Parse("{\"scope\":\"model\",\"model_ref\":\"bad ref\"}"); CHECK(validate_task_stop(body, scope, sizeof scope, ref, sizeof ref, err, sizeof err) != 0); cJSON_Delete(body);
  char *t = str_truncate_dup("مرحبا بالعالم الجميل", 7); CHECK(strstr(t, "[truncated]") != NULL); free(t);       /* never cuts inside a UTF-8 sequence */
  char buf[8]; str_copy(buf, sizeof buf, "مرحبا"); CHECK(strlen(buf) <= 7 && (((unsigned char)buf[strlen(buf)]) == 0));
  DONE();
}
