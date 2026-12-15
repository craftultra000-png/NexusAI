#ifndef SEC_LAC_H
#define SEC_LAC_H
int lac_init(const char *secrets_dir, int port);
const char *lac_token(void);
/* new session token (the old link/cookie stop working immediately); persisted with mode 0600 */
int lac_rotate(const char *secrets_dir);
int lac_check_host(const char *host_header);
/* origin may be NULL; require_present=1 for WebSocket */
int lac_check_origin(const char *origin, int require_present);
int lac_check_auth(const char *cookie_header, const char *token_header);
#endif
