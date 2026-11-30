#include "humidity_manager.h"
#include <stdio.h>
#include "sl_si91x_si70xx.h"
#include "sl_si91x_i2c.h"
#include "sl_i2c_instances.h"

static float current_humidity = 0.0f;

void humidity_manager_init(void)
{
    sl_i2c_status_t i2c_status = sl_i2c_driver_init(SL_I2C2, &sl_i2c_i2c2_config);
    if (i2c_status != SL_I2C_SUCCESS) {
        printf("Si7021 I2C2 init failed: %lu\r\n", (unsigned long)i2c_status);
    }

    sl_i2c_status_t fifo_status = sl_i2c_driver_configure_fifo_threshold(SL_I2C2, 0, 0);
    if (fifo_status != SL_I2C_SUCCESS) {
        printf("Si7021 I2C2 FIFO config failed: %lu\r\n", (unsigned long)fifo_status);
    }

    sl_status_t status = sl_si91x_si70xx_init(SL_I2C2, 0x40, SL_EID_SECOND_BYTE);
    if (status != SL_STATUS_OK) {
        printf("Si7021 init failed: %lu\r\n", (unsigned long)status);
    } else {
        printf("Si7021 init successful\r\n");
    }
}

void humidity_manager_update(void)
{
    uint32_t humid_data = 0;
    sl_status_t status = sl_si91x_si70xx_measure_humidity(SL_I2C2, 0x40, &humid_data);
    if (status == SL_STATUS_OK) {
        current_humidity = (float)humid_data;
        printf("Si7021 Humidity: %.1f %%\r\n", (double)current_humidity);
    } else {
        printf("Si7021 measure humidity failed: %lu\r\n", (unsigned long)status);
    }
}

float humidity_manager_get_humidity(void)
{
    return current_humidity;
}
