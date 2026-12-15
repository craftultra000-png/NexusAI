#ifndef CONV_CONTEXT_BUILDER_H
#define CONV_CONTEXT_BUILDER_H
#include <cjson/cJSON.h>
/* Renders the conversation before a given user message as text. When the char budget is exceeded the OLDEST turns are
   left out of what is sent (never deleted from storage) and *trimmed is set so the UI can say so. */
char *context_build_history(const char *conv_id, const char *until_msg_id, int max_chars, int *trimmed);
#endif
