#ifndef COMMON_IDS_H
#define COMMON_IDS_H
#include <stddef.h>
#define ID_LEN 40
void random_bytes(void *buf, size_t n);
void random_hex(char *out, size_t nbytes); /* out needs 2*nbytes+1 */
void id_new(const char *prefix, char out[ID_LEN]);
int id_valid(const char *id);
#endif
