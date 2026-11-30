#ifndef DEEP_SLEEP_H
#define DEEP_SLEEP_H

#include <stdbool.h>

void deep_sleep_init(void);
bool deep_sleep_enter(void);

#endif /* DEEP_SLEEP_H */
