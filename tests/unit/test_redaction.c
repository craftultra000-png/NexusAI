#include "test_harness.h"
#include "security/redaction.h"
#include <string.h>
int main(void) {
  redaction_register("my-very-secret-value-123");
  char a[200] = "token=my-very-secret-value-123 done"; redact_inplace(a); CHECK(!strstr(a, "very-secret")); CHECK(strstr(a, "***"));
  char b[200] = "key AIzaSyA1234567890abcdefghijk end"; redact_inplace(b); CHECK(!strstr(b, "AIzaSy")); CHECK(strstr(b, "[REDACTED]"));
  char c[200] = "Authorization: Bearer abcdef0123456789xyz"; redact_inplace(c); CHECK(!strstr(c, "abcdef0123")); CHECK(strstr(c, "Bearer"));
  char d[200] = "gsk_abcdefghijklmnop1234 and sk-or-v1-abcdefghijklmnop1234"; redact_inplace(d); CHECK(!strstr(d, "gsk_abc")); CHECK(!strstr(d, "sk-or-v1"));
  char e[100] = "nothing secret here"; redact_inplace(e); CHECK(!strcmp(e, "nothing secret here"));
  char f[100] = "short sk-1 stays"; redact_inplace(f); CHECK(strstr(f, "sk-1"));
  DONE();
}
