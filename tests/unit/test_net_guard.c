#include "test_harness.h"
#include "security/net_guard.h"
#include <string.h>

int main(void) {
  char err[200], pin[600];
  CHECK(net_guard_check_url("http://127.0.0.1:8765/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://10.1.2.3/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://172.20.1.2/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://192.168.1.20/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://169.254.169.254/latest/meta-data/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://100.64.0.1/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://192.0.2.8/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://198.51.100.4/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://203.0.113.5/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://[::1]/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://[fc00::1]/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://[2001:db8::1]/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("https://user:pass@8.8.8.8/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("ftp://8.8.8.8/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("https://8.8.8.8/", err, sizeof err) == 0);
  CHECK(net_guard_resolve_url("https://8.8.8.8/", pin, sizeof pin, err, sizeof err) == 0 && pin[0] == '\0');
  CHECK(net_guard_check_url("https://[2606:4700:4700::1111]/", err, sizeof err) == 0);
  CHECK(net_guard_check_url("http://8.8.8.8:999999999999999999999/", err, sizeof err) != 0);
  CHECK(net_guard_check_url("http://localhost/", err, sizeof err) != 0);
  DONE();
}
