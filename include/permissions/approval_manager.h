#ifndef PERM_APPROVAL_MANAGER_H
#define PERM_APPROVAL_MANAGER_H
#include "common/ids.h"
#include "permissions/operation_classifier.h"
#include "tools/tool.h"
/* blocks the calling task until the user decides (or timeout / cancel). 1 approved, 0 denied */
int approval_request(const tool_ctx_t *ctx, const char *toolcall_id, const op_info_t *op, char approval_id_out[ID_LEN]);
/* from the API: 0 ok, -1 unknown or already decided */
int approval_resolve(const char *id, int approve);
int approval_pending_count(void);
void approval_cancel_pending(const char *task_id, const char *model_ref);
#endif
