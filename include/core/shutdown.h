#ifndef CORE_SHUTDOWN_H
#define CORE_SHUTDOWN_H
void shutdown_install_handlers(void);
/* graceful stop requested through the API: delays slightly so the HTTP reply can be delivered */
void shutdown_request_async(int delay_ms);
#endif
