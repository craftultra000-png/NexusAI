#include "test_harness.h"
#include "protocol/json_codec.h"
#include "protocol/request_validator.h"
#include <stdlib.h>
#include <string.h>
int main(void) {
  const char *t = "Some analysis {not json} here.\n```json\n{\"conclusion\":\"up {x}\",\"label\":\"up\",\"confidence\":0.6}\n```\n";
  cJSON *j = json_extract_parse(t); CHECK(j != NULL); CHECK(j && !strcmp(json_str(j, "label", ""), "up")); CHECK(j && !strcmp(json_str(j, "conclusion", ""), "up {x}")); cJSON_Delete(j);
  CHECK(json_extract_parse("no json at all") == NULL); CHECK(json_extract_parse("{broken") == NULL);
  j = json_extract_parse("pre {\"a\":1} mid {\"b\":{\"c\":2}} post"); CHECK(j && cJSON_GetObjectItemCaseSensitive(j, "b")); cJSON_Delete(j);
  char *s = json_strip_trailing(t); CHECK(strstr(s, "Some analysis") && !strstr(s, "conclusion")); free(s);
  s = json_strip_trailing("text then {\"a\":1} and more text"); CHECK(strstr(s, "more text") && strstr(s, "{\"a\":1}")); free(s);   /* object not at the end: keep everything */
  char prov[40], model[100];
  CHECK(split_model_ref("mock/some-model", prov, sizeof prov, model, sizeof model) == 0 && !strcmp(prov, "mock") && !strcmp(model, "some-model"));
  CHECK(split_model_ref("openrouter/qwen/qwen3-x:free", prov, sizeof prov, model, sizeof model) == 0 && !strcmp(model, "qwen/qwen3-x:free"));
  CHECK(split_model_ref("nomodel", prov, sizeof prov, model, sizeof model) != 0); CHECK(split_model_ref("Bad Prov/x", prov, sizeof prov, model, sizeof model) != 0);
  CHECK(validate_name("gemini", 32) && !validate_name("Gemini", 32) && !validate_name("", 32) && !validate_name("a b", 32));
  CHECK(validate_model_name("gemini-3.5-flash-lite") && !validate_model_name("x;rm -rf") && !validate_model_name("a b"));
  cJSON *b = cJSON_Parse("{\"content\":\"hi\",\"models\":[{\"provider\":\"a\",\"model\":\"m\"}]}"); char err[100];
  CHECK(validate_send_message(b, 8, err, sizeof err) == 0); cJSON_Delete(b);
  b = cJSON_Parse("{\"content\":\"hi\",\"models\":[],\"mode\":\"x\"}"); CHECK(validate_send_message(b, 8, err, sizeof err) != 0); cJSON_Delete(b);
  b = cJSON_Parse("{\"content\":\"hi\",\"models\":[{\"provider\":\"a\",\"model\":\"m\"}],\"mode\":\"bogus\"}"); CHECK(validate_send_message(b, 8, err, sizeof err) != 0); cJSON_Delete(b);
  b = cJSON_Parse("{\"content\":\"hi\",\"models\":[{\"provider\":\"a\",\"model\":\"m\"}],\"options\":{\"environment\":\"other\"}}"); CHECK(validate_send_message(b, 8, err, sizeof err) != 0); cJSON_Delete(b);
  b = cJSON_Parse("{\"content\":\"hi\",\"models\":[{\"provider\":\"a\",\"model\":\"m\"}],\"options\":{\"environment\":\"termux\",\"bash\":true,\"tools\":false}}"); CHECK(validate_send_message(b, 8, err, sizeof err) != 0); cJSON_Delete(b);
  b = cJSON_Parse("{\"content\":\"hi\",\"models\":[{\"provider\":\"a\",\"model\":\"m\"}],\"options\":{\"environment\":\"workspace\",\"bash\":true,\"tools\":true}}"); CHECK(validate_send_message(b, 8, err, sizeof err) != 0); cJSON_Delete(b);
  b = cJSON_Parse("{\"content\":\"hi\",\"models\":[{\"provider\":\"a\",\"model\":\"m\"}],\"options\":{\"environment\":\"termux\",\"bash\":true,\"tools\":true}}"); CHECK(validate_send_message(b, 8, err, sizeof err) == 0); cJSON_Delete(b);
  DONE();
}
