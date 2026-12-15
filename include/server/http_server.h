#ifndef SERVER_HTTP_SERVER_H
#define SERVER_HTTP_SERVER_H
#include "app/app_config.h"
int http_server_start(const app_config_t *cfg);     /* returns when the process is stopping */
int ws_client_count(void);
void ws_broadcast(const char *json);
void ws_close_all(void);                              /* after a token rotation: clients reconnect with the new cookie */
int ws_serve(int fd, const char *ws_key);           /* handshake + loop; closes nothing */
#endif
