#ifndef COMMON_STRING_UTILS_H
#define COMMON_STRING_UTILS_H
#include <stddef.h>
#include <stdio.h>
typedef struct { char *d; size_t n, cap; } sb_t;
void sb_init(sb_t *s);
void sb_free(sb_t *s);
void sb_append(sb_t *s, const char *str);
void sb_appendn(sb_t *s, const char *str, size_t n);
void sb_appendf(sb_t *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* returns malloc'ed string ("" when empty) and resets the builder */
char *sb_take(sb_t *s);
char *str_dup(const char *s);
char *str_fmt(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void str_copy(char *dst, size_t n, const char *src);
int str_starts(const char *s, const char *prefix);
int str_ends(const char *s, const char *suffix);
char *str_trim(char *s);
int str_icontains(const char *hay, const char *needle);
void str_lower(char *s);
/* cut at a UTF-8 boundary; appends a marker when truncated; result is malloc'ed */
char *str_truncate_dup(const char *s, size_t max);
size_t utf8_safe_len(const char *s, size_t max);
char *file_read_all(const char *path, size_t *len, size_t max);
int file_write_all(const char *path, const char *data, size_t len, int mode);
int mkdir_p(const char *path, int mode);
#endif
