#ifndef OBS_LOGGER_H
#define OBS_LOGGER_H
typedef enum { LOG_ENGINE, LOG_PROVIDERS, LOG_TOOLS, LOG_SECURITY, LOG_N } log_ch_t;
typedef enum { L_DEBUG, L_INFO, L_WARN, L_ERROR } log_lvl_t;
int log_init(const char *dir, log_lvl_t min, int also_stderr);
void log_write(log_ch_t ch, log_lvl_t lvl, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void log_close(void);
#define LOGD(ch, ...) log_write(ch, L_DEBUG, __VA_ARGS__)
#define LOGI(ch, ...) log_write(ch, L_INFO, __VA_ARGS__)
#define LOGW(ch, ...) log_write(ch, L_WARN, __VA_ARGS__)
#define LOGE(ch, ...) log_write(ch, L_ERROR, __VA_ARGS__)
#endif
