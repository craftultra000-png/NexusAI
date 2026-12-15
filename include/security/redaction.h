#ifndef SEC_REDACTION_H
#define SEC_REDACTION_H
void redaction_register(const char *secret);
void redact_inplace(char *buf);
char *redact_dup(const char *s);
#endif
