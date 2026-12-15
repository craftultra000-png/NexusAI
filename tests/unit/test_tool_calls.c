#include "test_harness.h"
#include "permissions/operation_classifier.h"
#include "tools/tool.h"
#include <stdlib.h>
#include <string.h>

static void check_call(const char *text, const char *tool, const char *key, const char *value) {
  char name[48] = {0}; cJSON *args = NULL;
  int rc = tool_extract_request(text, name, sizeof name, &args);
  CHECK(rc == 1);
  CHECK(!strcmp(name, tool));
  CHECK(args && cJSON_IsString(cJSON_GetObjectItemCaseSensitive(args, key)) &&
        !strcmp(cJSON_GetObjectItemCaseSensitive(args, key)->valuestring, value));
  cJSON_Delete(args);
}
int main(void) {
  check_call("```tool\n{\"name\":\"web_search\",\"args\":{\"query\":\"ad revenue\"}}\n```", "web_search", "query", "ad revenue");
  check_call("```tool\n{\"name\":\"web_search\",\"arguments\":{\"q\":\"current rates\"}}\n```", "web_search", "query", "current rates");
  check_call("```tool\n{\"function\":{\"name\":\"web_search\",\"arguments\":\"{\\\"query\\\":\\\"market trends\\\"}\"}}\n```", "web_search", "query", "market trends");
  check_call("```tool\n{\"name\":\"search_files\",\"parameters\":{\"query\":\"TODO\",\"path\":\".\"}}\n```", "search_files", "pattern", "TODO");
  check_call("```tool\n{\"name\":\"web_search\",\"query\":\"creator earnings\"}\n```", "web_search", "query", "creator earnings");
  check_call("```tool\n{\"name\":\"browser_open\",\"args\":{\"url\":\"https://www.binance.com\"}}\n```", "browser_open", "url", "https://www.binance.com");
  check_call("```tool\n{\"name\":\"run_bash\",\"args\":{\"cmd\":\"pwd\"}}\n```", "run_bash", "command", "pwd");

  char name[48] = {0}; cJSON *args = NULL;
  CHECK(tool_extract_request("```tool\n{broken}\n```", name, sizeof name, &args) == -1);
  char *prompt = tools_prompt_text(0, 1, 1, 0);
  CHECK(strstr(prompt, "web_search") && strstr(prompt, "\"query\""));
  CHECK(strstr(prompt, "search_files") && strstr(prompt, "\"pattern\""));
  CHECK(strstr(prompt, "browser_open") && strstr(prompt, "directly without web_search"));
  CHECK(strstr(prompt, "fetch_url") && strstr(prompt, "selected result URL"));
  CHECK(strstr(prompt, "temporary session per task") && strstr(prompt, "require user approval"));
  CHECK(tool_find("browser_open") != NULL && tool_find("browser_open")->read_only);
  CHECK(strstr(prompt, "run_bash") && !strstr(prompt, "run_process"));
  free(prompt);
  cJSON *browser_args = cJSON_CreateObject(); cJSON_AddStringToObject(browser_args, "url", "https://8.8.8.8/");
  op_info_t browser_op; char browser_error[200] = "";
  CHECK(op_describe("browser_open", browser_args, &browser_op, browser_error, sizeof browser_error) == 0);
  CHECK(browser_op.cls == OP_EXTERNAL_READ && !strcmp(browser_op.target, "https://8.8.8.8/"));
  cJSON_ReplaceItemInObjectCaseSensitive(browser_args, "url", cJSON_CreateString("http://127.0.0.1/"));
  CHECK(op_describe("browser_open", browser_args, &browser_op, browser_error, sizeof browser_error) != 0);
  cJSON_ReplaceItemInObjectCaseSensitive(browser_args, "url", cJSON_CreateString("https://8.8.8.8/"));
  cJSON_AddStringToObject(browser_args, "action", "click");
  CHECK(op_describe("browser_open", browser_args, &browser_op, browser_error, sizeof browser_error) != 0);
  cJSON_AddStringToObject(browser_args, "selector", "#go");
  CHECK(op_describe("browser_open", browser_args, &browser_op, browser_error, sizeof browser_error) == 0 && browser_op.cls == OP_EXTERNAL_SEND);
  cJSON_Delete(browser_args);
  browser_args = cJSON_CreateObject(); cJSON_AddStringToObject(browser_args, "action", "read");
  CHECK(op_describe("browser_open", browser_args, &browser_op, browser_error, sizeof browser_error) == 0);
  cJSON_Delete(browser_args);
  DONE();
}
