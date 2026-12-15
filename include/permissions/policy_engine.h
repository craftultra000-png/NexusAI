#ifndef PERM_POLICY_ENGINE_H
#define PERM_POLICY_ENGINE_H
#include "permissions/operation_classifier.h"
typedef enum { POL_ALLOW, POL_ASK, POL_DENY } policy_decision_t;
int policy_load(void);
void policy_set_user_approval_level(const char *key, const char *value);
policy_decision_t policy_decide(const op_info_t *op, char *reason, size_t n);
int policy_exec_allowed(const char *exe);
/* argv for a named command (malloc'ed NULL-terminated array of strings) or NULL */
char **policy_named_command(const char *group, const char *name);
int policy_max_output(void);
int policy_max_file(void);
int policy_max_process_seconds(void);
void policy_free_argv(char **argv);
#endif
