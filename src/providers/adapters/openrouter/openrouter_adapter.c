#include "providers/openai_compat.h"
/* OpenRouter: OpenAI dialect; optional attribution headers come from providers.json extra_headers */
const adapter_t ADAPTER_OPENROUTER = {"openrouter", openai_generate, openai_discover};
