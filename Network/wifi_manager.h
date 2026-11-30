#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <stdbool.h>

void wifi_manager_init(void);
bool wifi_manager_connect(void);
bool wifi_manager_disconnect(void);

#endif
