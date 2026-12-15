#include "collaboration/collab.h"
#include "common/string_utils.h"
#include <stdlib.h>
#include <string.h>

const char *SYS_COLLAB =
  "You are one of several independent AI analysts collaborating through a platform. Be accurate, specific and honest about uncertainty. "
  "Reply in the same language as the user's task. Rely on facts given in the task or in the research sources; if a needed fact is missing, "
  "say so instead of guessing. Never claim to have browsed the web or seen data that is not shown below.";

char *prompt_task_block(const task_ctx_t *t) {
  sb_t b; sb_init(&b);
  sb_appendf(&b, "TASK:\n%s\n\n", t->prompt);
  if (t->history && *t->history) sb_appendf(&b, "CONVERSATION CONTEXT (earlier turns):\n%s\n", t->history);
  if (t->research_text && *t->research_text) sb_appendf(&b, "%s\n", t->research_text);
  else if (t->research_note[0]) sb_appendf(&b, "NOTE: %s\n\n", t->research_note);
  else sb_append(&b, "No external research was used for this task.\n\n");
  return sb_take(&b);
}
char *prompt_independent(const task_ctx_t *t) {
  char *blk = prompt_task_block(t);
  char *r = str_fmt("%sINSTRUCTIONS:\nAnalyse the task independently. You cannot see other analysts' work. Give your key findings, reasoning, assumptions, evidence "
                    "(cite [S#] when sources are provided) and uncertainties.\nEnd your answer with a JSON block in a ```json fence:\n"
                    "{\"conclusion\":\"<=25 words\",\"label\":\"a short categorical answer if the task asks for a prediction or a choice (for example up/down/flat or yes/no), otherwise empty\",\"confidence\":0.0}\n", blk);
  free(blk); return r;
}
char *prompt_discussion(const task_ctx_t *t, const char *own, const char *others, int round) {
  char *blk = prompt_task_block(t);
  char *r = str_fmt("%sYOUR LATEST POSITION:\n%s\n\nOTHER ANALYSTS' LATEST POSITIONS (each labelled with its author):\n%s\n"
                    "DISCUSSION ROUND %d.\nCritique the other analyses on substance: errors, unsupported claims, missing evidence, hidden assumptions. State which points you accept "
                    "and which you reject, and why. Do NOT agree merely because others agree; change your position only for reasons you state explicitly. "
                    "Keep it focused.\nEnd with a JSON block in a ```json fence:\n"
                    "{\"stance\":\"maintain|revise\",\"remaining_disagreements\":[\"...\"],\"converged\":false}\n"
                    "Set converged to true only if you no longer have substantive disagreements with the others.\n", blk, own, others, round);
  free(blk); return r;
}
char *prompt_revision(const task_ctx_t *t, const char *own_initial, const char *digest) {
  char *blk = prompt_task_block(t);
  char *r = str_fmt("%sYOUR INITIAL ANALYSIS:\n%s\n\nTHE DISCUSSION (latest positions of all analysts):\n%s\n"
                    "Give your FINAL position after the discussion. Output ONLY a JSON object with these fields:\n"
                    "{\"final_position\":\"your final answer\",\"changed\":true|false,\"what_changed\":[\"...\"],\"reason\":\"why you changed or kept your position\","
                    "\"evidence\":[\"...\"],\"remaining_objections\":[\"objections you still hold against the others' views\"],\"label\":\"same kind of short label as before, or empty\","
                    "\"confidence\":0.0}\n", blk, own_initial, digest);
  free(blk); return r;
}
char *prompt_synthesis(const task_ctx_t *t, const char *digest) {
  char *blk = prompt_task_block(t);
  char *r = str_fmt("%sYou are the neutral synthesizer. Several analysts worked independently, discussed, and revised their positions. Their material:\n\n%s\n"
                    "Write the final report in the user's language, in Markdown, with these sections: 1) Executive summary 2) Points of agreement 3) Points of disagreement "
                    "4) Evidence and sources (cite [S#] if sources exist) 5) What changed after the discussion and why 6) Objections that remain (name the model that holds each) "
                    "7) Uncertainty and limits 8) Recommendation or next steps.\nRules: do not hide dissent to look unanimous; agreement between models is not proof of truth, "
                    "so separate evidence-backed conclusions from mere consensus; do not invent facts or sources.\n", blk, digest);
  free(blk); return r;
}
