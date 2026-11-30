#ifndef CHECKPOINT_MANAGER_H
#define CHECKPOINT_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    uint32_t node_id;
    uint32_t cycle_count;
    uint32_t last_state;
    float    last_temperature;
    float    last_voltage;
    uint32_t last_command_code;

    /* Set to 1 just before entering deep sleep so APP_BOOT knows this
     * is a DST wakeup (M4 resets on wake) rather than a cold power-on. */
    uint32_t wakeup_from_sleep;

} checkpoint_data_t;

void checkpoint_manager_init(void);
bool checkpoint_manager_is_ready(void);
bool checkpoint_manager_load(checkpoint_data_t *out);
bool checkpoint_manager_save(const checkpoint_data_t *data);
void checkpoint_manager_clear(void);

#endif /* CHECKPOINT_MANAGER_H */
