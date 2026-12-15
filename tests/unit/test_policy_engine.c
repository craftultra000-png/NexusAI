#include "test_harness.h"
#include "app/app_config.h"
#include "permissions/operation_classifier.h"
#include "permissions/policy_engine.h"
#include "security/path_guard.h"
#include <stdlib.h>
#include <string.h>
static policy_decision_t dec(const char *tool, op_class_t c, int named) {
  op_info_t o; memset(&o, 0, sizeof o); o.cls = c; o.named_command = named; snprintf(o.tool, sizeof o.tool, "%s", tool); char r[100]; return policy_decide(&o, r, sizeof r);
}
int main(void) {
  app_config_t c; app_config_load(&c, "."); policy_load();
  CHECK(dec("read_file", OP_READ, 0) == POL_ALLOW); CHECK(dec("write_file", OP_WRITE_NEW, 0) == POL_ALLOW);
  CHECK(dec("move_file", OP_MOVE, 0) == POL_ALLOW); CHECK(dec("write_file", OP_WRITE_OVERWRITE, 0) == POL_ASK);
  CHECK(dec("delete_file", OP_DELETE, 0) == POL_ASK); CHECK(dec("run_process", OP_EXECUTE, 0) == POL_ALLOW);
  CHECK(dec("run_test", OP_EXECUTE, 1) == POL_ALLOW); CHECK(dec("run_bash", OP_EXECUTE, 0) == POL_ALLOW);
  CHECK(dec("send_file", OP_EXTERNAL_SEND, 0) == POL_ALLOW); CHECK(dec("fetch_url", OP_EXTERNAL_READ, 0) == POL_ALLOW);
  CHECK(policy_exec_allowed("python3") && policy_exec_allowed("make")); CHECK(!policy_exec_allowed("rm")); CHECK(!policy_exec_allowed("curl")); CHECK(!policy_exec_allowed("bash"));
  char **av = policy_named_command("run_test", "make"); CHECK(av && !strcmp(av[0], "make") && !strcmp(av[1], "test") && !av[2]); policy_free_argv(av);
  CHECK(policy_named_command("run_test", "nope") == NULL);
  const char *td = getenv("TMPDIR"); char ws[300]; snprintf(ws, sizeof ws, "%s/aip-pe-XXXXXX", td && *td ? td : "/tmp"); char *d = mkdtemp(ws);
  if (!d) { printf("  mkdtemp failed\n"); return 1; } char wsd[300]; snprintf(wsd, sizeof wsd, "%s/w", d); path_guard_init(wsd); policy_load();
  char fixture[400]; snprintf(fixture, sizeof fixture, "%s/source.txt", wsd); FILE *fp = fopen(fixture, "w"); if (fp) { fputs("source", fp); fclose(fp); }
  op_info_t op; char err[200]; cJSON *a;
  a = cJSON_Parse("{\"argv\":[\"rm\",\"-rf\",\"x\"]}"); CHECK(op_describe("run_process", a, &op, err, sizeof err) != 0); cJSON_Delete(a);
  a = cJSON_Parse("{\"argv\":[\"/bin/ls\"]}"); CHECK(op_describe("run_process", a, &op, err, sizeof err) != 0); cJSON_Delete(a);   /* absolute executable paths are refused */
  a = cJSON_Parse("{\"argv\":[\"ls\",\"-la\"]}"); CHECK(op_describe("run_process", a, &op, err, sizeof err) == 0 && op.cls == OP_EXECUTE); cJSON_Delete(a);
  a = cJSON_Parse("{\"command\":\"pwd && printf ok\"}"); CHECK(op_describe("run_bash", a, &op, err, sizeof err) == 0 && op.cls == OP_EXECUTE); cJSON_Delete(a);
  a = cJSON_Parse("{\"command\":\"\"}"); CHECK(op_describe("run_bash", a, &op, err, sizeof err) != 0); cJSON_Delete(a);
  a = cJSON_Parse("{\"path\":\"a.txt\",\"content\":\"hello\"}"); CHECK(op_describe("write_file", a, &op, err, sizeof err) == 0 && op.cls == OP_WRITE_NEW && op.bytes == 5); cJSON_Delete(a);
  a = cJSON_Parse("{\"from\":\"source.txt\",\"to\":\"target.txt\"}"); CHECK(op_describe("move_file", a, &op, err, sizeof err) == 0 && op.cls == OP_MOVE); cJSON_Delete(a);
  snprintf(fixture, sizeof fixture, "%s/target.txt", wsd); fp = fopen(fixture, "w"); if (fp) { fputs("destination", fp); fclose(fp); }
  a = cJSON_Parse("{\"from\":\"source.txt\",\"to\":\"target.txt\"}"); CHECK(op_describe("move_file", a, &op, err, sizeof err) == 0 && op.cls == OP_WRITE_OVERWRITE); cJSON_Delete(a);
  a = cJSON_Parse("{\"path\":\"../x\",\"content\":\"hello\"}"); CHECK(op_describe("write_file", a, &op, err, sizeof err) != 0); cJSON_Delete(a);
  a = cJSON_Parse("{\"path\":\"a.txt\",\"content\":\"x\",\"mode\":\"weird\"}"); CHECK(op_describe("write_file", a, &op, err, sizeof err) != 0); cJSON_Delete(a);
  a = cJSON_Parse("{\"url\":\"http://127.0.0.1:8765/api/health\"}"); CHECK(op_describe("fetch_url", a, &op, err, sizeof err) != 0); cJSON_Delete(a);   /* SSRF to loopback */
  a = cJSON_Parse("{\"url\":\"file:///etc/passwd\"}"); CHECK(op_describe("fetch_url", a, &op, err, sizeof err) != 0); cJSON_Delete(a);
  a = cJSON_Parse("{\"url\":\"http://169.254.169.254/latest\"}"); CHECK(op_describe("fetch_url", a, &op, err, sizeof err) != 0); cJSON_Delete(a);
  CHECK(op_describe("no_such_tool", cJSON_Parse("{}"), &op, err, sizeof err) != 0);
  DONE();
}
