#ifndef WEB_PORTAL_H
#define WEB_PORTAL_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

bool web_portal_init(void);
void web_portal_poll(void);

#ifdef __cplusplus
}
#endif

#endif
