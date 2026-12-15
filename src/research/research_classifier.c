#include "research/research.h"
#include "common/string_utils.h"
#include <stdlib.h>
#include <string.h>

static const char *KW[] = {
  "today", "tonight", "right now", "currently", "current ", "latest", "recent", "news", "price", "prices", "exchange rate", "release date",
  "released", "who is the", "score", "weather", "this week", "this month", "this year", "2025", "2026", "2027", "stock", "market", "forecast",
  "xau", "gold", "bitcoin", "btc", "http://", "https://", "search for", "look up", "is it still", "up to date",
  "اليوم", "الآن", "حالي", "آخر", "أحدث", "اخبار", "أخبار", "سعر", "أسعار", "موعد", "متى", "هل صدر", "طقس", "نتيجة", "الذهب", "ذهب",
  "ابحث", "بحث عن", "تحليل السوق", "توقع"};

research_decision_t research_classify(const char *prompt, int mode) {
  research_decision_t d; memset(&d, 0, sizeof d);
  if (mode == 1) { d.needs = 1; str_copy(d.kind, sizeof d.kind, "forced"); str_copy(d.reason, sizeof d.reason, "research forced on by the user"); return d; }
  if (mode == 2) { d.needs = 0; str_copy(d.kind, sizeof d.kind, "forced"); str_copy(d.reason, sizeof d.reason, "research disabled by the user"); return d; }
  char *low = str_dup(prompt ? prompt : ""); str_lower(low);
  for (size_t i = 0; i < sizeof KW / sizeof KW[0]; i++) {
    if (strstr(low, KW[i])) {
      d.needs = 1; str_copy(d.kind, sizeof d.kind, "volatile");
      snprintf(d.reason, sizeof d.reason, "the task depends on current information (matched \"%s\")", KW[i]); free(low); return d;
    }
  }
  free(low); d.needs = 0; str_copy(d.kind, sizeof d.kind, "stable");
  str_copy(d.reason, sizeof d.reason, "the task looks answerable without fresh external data");
  return d;
}
