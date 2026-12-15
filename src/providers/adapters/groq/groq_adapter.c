#include "providers/openai_compat.h"
/* Groq speaks the OpenAI chat-completions dialect */
const adapter_t ADAPTER_GROQ = {"groq", openai_generate, openai_discover};
