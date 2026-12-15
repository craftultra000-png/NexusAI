#ifndef PERM_OPERATION_CLASSIFIER_H
#define PERM_OPERATION_CLASSIFIER_H
#include <cjson/cJSON.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
typedef enum { OP_READ, OP_WRITE_NEW, OP_WRITE_OVERWRITE, OP_DELETE, OP_EXECUTE, OP_EXTERNAL_READ, OP_EXTERNAL_SEND, OP_MOVE } op_class_t;
typedef struct {
  op_class_t cls; char tool[32]; char target[PATH_MAX]; char effect[420]; char destination[256];
  int64_t bytes; int named_command; /* run_test / build_project */
} op_info_t;
const char *op_class_name(op_class_t c);
const char *op_display_path(const char *abs); /* path relative to the workspace, for messages shown to the user */
/* validates arguments, resolves paths inside the workspace and describes the operation. 0 ok, -1 invalid (err set) */
int op_describe(const char *tool, const cJSON *args, op_info_t *out, char *err, size_t en);
#endif
