#include "tools/tools_impl.h"
#include "common/string_utils.h"
#include "common/time_utils.h"
#include "common/process_runner.h"
#include "security/path_guard.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
int process_run(char *const argv[], const char *cwd, int timeout_s, size_t max_out, cancel_t *c, char **out, int *exit_code, int *timed_out) {
  int pfd[2]; if (pipe(pfd) != 0) return -1;
  pid_t pid = fork();
  if (pid < 0) { close(pfd[0]); close(pfd[1]); return -1; }
  if (pid == 0) {
    setsid(); dup2(pfd[1], 1); dup2(pfd[1], 2); close(pfd[0]); close(pfd[1]);
    int devnull = open("/dev/null", O_RDONLY); if (devnull >= 0) { dup2(devnull, 0); close(devnull); }
    for (int fd = 3; fd < 256; fd++) close(fd);
    struct rlimit rl = {(rlim_t)(timeout_s + 5), (rlim_t)(timeout_s + 5)}; setrlimit(RLIMIT_CPU, &rl);
    struct rlimit fs = {64 << 20, 64 << 20}; setrlimit(RLIMIT_FSIZE, &fs);
    const char *path = getenv("PATH"), *prefix = getenv("PREFIX"), *tmpdir = getenv("TMPDIR"), *termux = getenv("TERMUX_VERSION");
    const char *ld_library_path = getenv("LD_LIBRARY_PATH"), *android_data = getenv("ANDROID_DATA"), *android_root = getenv("ANDROID_ROOT");
    const char *android_runtime_root = getenv("ANDROID_RUNTIME_ROOT"), *android_tzdata_root = getenv("ANDROID_TZDATA_ROOT");
    const char *chromium_env = getenv("AIP_CHROMIUM_BINARY"), *driver_env = getenv("AIP_CHROMEDRIVER_BINARY"), *no_sandbox_env = getenv("AIP_CHROMIUM_NO_SANDBOX");
    char p[1024], pref[PATH_MAX], tmp[PATH_MAX], tv[128], libpath[PATH_MAX], adata[PATH_MAX], aroot[PATH_MAX];
    char aruntime[PATH_MAX], atzdata[PATH_MAX], chromium[PATH_MAX], driver[PATH_MAX], no_sandbox[8];
    snprintf(p, sizeof p, "%s", path ? path : "/usr/bin:/bin");
    snprintf(pref, sizeof pref, "%s", prefix ? prefix : ""); snprintf(tmp, sizeof tmp, "%s", tmpdir ? tmpdir : ""); snprintf(tv, sizeof tv, "%s", termux ? termux : "");
    snprintf(libpath, sizeof libpath, "%s", ld_library_path ? ld_library_path : "");
    snprintf(adata, sizeof adata, "%s", android_data ? android_data : ""); snprintf(aroot, sizeof aroot, "%s", android_root ? android_root : "");
    snprintf(aruntime, sizeof aruntime, "%s", android_runtime_root ? android_runtime_root : "");
    snprintf(atzdata, sizeof atzdata, "%s", android_tzdata_root ? android_tzdata_root : "");
    snprintf(chromium, sizeof chromium, "%s", chromium_env ? chromium_env : ""); snprintf(driver, sizeof driver, "%s", driver_env ? driver_env : "");
    snprintf(no_sandbox, sizeof no_sandbox, "%s", no_sandbox_env ? no_sandbox_env : "");
    environ = NULL; setenv("PATH", p, 1); setenv("HOME", path_guard_workspace(), 1); setenv("LANG", "C.UTF-8", 1);
    if (*pref) setenv("PREFIX", pref, 1);
    if (*tmp) setenv("TMPDIR", tmp, 1);
    if (*tv) setenv("TERMUX_VERSION", tv, 1);
    if (*libpath) setenv("LD_LIBRARY_PATH", libpath, 1);
    if (*adata) setenv("ANDROID_DATA", adata, 1);
    if (*aroot) setenv("ANDROID_ROOT", aroot, 1);
    if (*aruntime) setenv("ANDROID_RUNTIME_ROOT", aruntime, 1);
    if (*atzdata) setenv("ANDROID_TZDATA_ROOT", atzdata, 1);
    if (*chromium) setenv("AIP_CHROMIUM_BINARY", chromium, 1);
    if (*driver) setenv("AIP_CHROMEDRIVER_BINARY", driver, 1);
    if (*no_sandbox) setenv("AIP_CHROMIUM_NO_SANDBOX", no_sandbox, 1);
    if (cwd && chdir(cwd) != 0) _exit(126);
    execvp(argv[0], argv); _exit(127);
  }
  close(pfd[1]); fcntl(pfd[0], F_SETFL, O_NONBLOCK);
  sb_t b; sb_init(&b); int64_t t0 = mono_ms(); int killed = 0; *timed_out = 0; char buf[4096];
  for (;;) {
    struct pollfd pf = {pfd[0], POLLIN, 0}; int pr = poll(&pf, 1, 100);
    if (pr > 0) {
      ssize_t n = read(pfd[0], buf, sizeof buf);
      if (n > 0) { if (b.n < max_out) sb_appendn(&b, buf, (size_t)n); continue; }
      if (n == 0) break;
    }
    if (!killed && (mono_ms() - t0 > (int64_t)timeout_s * 1000 || cancel_is(c))) { *timed_out = !cancel_is(c); kill(-pid, SIGKILL); killed = 1; }
    if (killed && mono_ms() - t0 > (int64_t)timeout_s * 1000 + 3000) break;
  }
  close(pfd[0]); int st = 0; waitpid(pid, &st, 0);
  *exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -WTERMSIG(st);
  *out = sb_take(&b); return 0;
}
