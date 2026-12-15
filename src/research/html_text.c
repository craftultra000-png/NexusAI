#include "research/research.h"
#include "common/string_utils.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

char *url_encode(const char *s) {
  sb_t b; sb_init(&b);
  for (; s && *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') sb_appendn(&b, (const char *)&c, 1);
    else sb_appendf(&b, "%%%02X", c);
  }
  return sb_take(&b);
}
static int skip_block(const char **p, const char *tag) {
  char open[16], close[16]; snprintf(open, sizeof open, "<%s", tag); snprintf(close, sizeof close, "</%s", tag);
  if (strncasecmp(*p, open, strlen(open)) != 0) return 0;
  const char *e = strcasestr(*p, close); if (!e) { *p += strlen(*p); return 1; }
  const char *gt = strchr(e, '>'); *p = gt ? gt + 1 : e + strlen(e); return 1;
}
static const char *ENT[][2] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&#x27;", "'"}, {"&nbsp;", " "}, {"&apos;", "'"}};
char *html_to_text(const char *html, size_t max_chars) {
  sb_t b; sb_init(&b); int last_space = 1;
  for (const char *p = html; p && *p && b.n < max_chars;) {
    if (*p == '<') {
      if (skip_block(&p, "script") || skip_block(&p, "style") || skip_block(&p, "noscript") || skip_block(&p, "svg")) continue;
      int block = strncasecmp(p, "<p", 2) == 0 || strncasecmp(p, "<br", 3) == 0 || strncasecmp(p, "<div", 4) == 0 || strncasecmp(p, "<li", 3) == 0 || strncasecmp(p, "<h", 2) == 0;
      const char *gt = strchr(p, '>'); p = gt ? gt + 1 : p + strlen(p);
      if (block && !last_space) { sb_append(&b, "\n"); last_space = 1; }
      continue;
    }
    if (*p == '&') {
      int done = 0;
      for (size_t i = 0; i < sizeof ENT / sizeof ENT[0]; i++) if (strncmp(p, ENT[i][0], strlen(ENT[i][0])) == 0) { sb_append(&b, ENT[i][1]); p += strlen(ENT[i][0]); done = 1; last_space = ENT[i][1][0] == ' '; break; }
      if (done) continue;
    }
    if (isspace((unsigned char)*p)) { if (!last_space) sb_append(&b, " "); last_space = 1; p++; continue; }
    sb_appendn(&b, p, 1); last_space = 0; p++;
  }
  char *r = sb_take(&b); char *t = str_trim(r); char *out = str_dup(t); free(r);
  return out;
}
