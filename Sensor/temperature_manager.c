#include "temperature_manager.h"
#include <stdio.h>
#include "cmsis_os2.h"
#include "sl_si91x_driver_gpio.h"
#include "sl_si91x_peripheral_gpio.h"
#include "cmsis_compiler.h"

static float current_temperature = 0.0f;

/* ===== EXTERNAL DS18B20 SENSOR ===== */
// GPIO 25 corresponds to Port B (1), Pin 9
#define DS18B20_PORT       1
#define DS18B20_PIN        9
#define DS18B20_PAD        25

static void delay_us(uint32_t us)
{
    // ~5 NOPs per us at 180MHz
    for (uint32_t i = 0; i < 5 * us; i++) {
        __NOP();
    }
}

static void onewire_drive_low(void) {
    sl_si91x_gpio_driver_set_pin_direction(DS18B20_PORT, DS18B20_PIN, (sl_si91x_gpio_direction_t)0); // Output
    sl_gpio_clear_pin_output((sl_gpio_port_t)DS18B20_PORT, DS18B20_PIN);
}

static void onewire_release(void) {
    sl_si91x_gpio_driver_set_pin_direction(DS18B20_PORT, DS18B20_PIN, (sl_si91x_gpio_direction_t)1); // Input
}

static uint8_t onewire_read(void) {
    // Read the PORT register to avoid Si91x sl_gpio_get_pin_input returning BIT_LOAD_REG
    uint32_t port_val = sl_gpio_get_port_input((sl_gpio_port_t)DS18B20_PORT);
    return (port_val & (1 << DS18B20_PIN)) ? 1 : 0;
}

void temperature_manager_init(void)
{
    // Initialize GPIO for 1-Wire
    sl_si91x_gpio_driver_enable_clock((sl_si91x_gpio_select_clock_t)0); // M4 GPIO CLK
    sl_si91x_gpio_driver_enable_pad_selection(DS18B20_PAD);
    sl_si91x_gpio_driver_enable_pad_receiver(DS18B20_PAD);
    
    // Set to Hi-Z to let the external 4.7k resistor pull the line high
    sl_si91x_gpio_driver_select_pad_driver_disable_state(DS18B20_PAD, (sl_si91x_gpio_driver_disable_state_t)0);
    
    // Start in released state (Input)
    onewire_release();
}

static uint8_t onewire_reset(void) {
    uint8_t presence;
    onewire_drive_low();
    delay_us(480);
    onewire_release();
    delay_us(70);
    presence = onewire_read();
    delay_us(410);
    return (presence == 0) ? 1 : 0; // Return 1 if presence pulse detected (pulled low)
}

static void onewire_write_bit(uint8_t bit) {
    onewire_drive_low();
    delay_us(2); // >1us
    if (bit) {
        onewire_release();
        delay_us(60);
    } else {
        delay_us(60);
        onewire_release();
    }
    delay_us(2); // Recovery time
}

static uint8_t onewire_read_bit(void) {
    uint8_t bit;
    onewire_drive_low();
    delay_us(2);
    onewire_release();
    delay_us(10); // Read near 15us from start of slot
    bit = onewire_read();
    delay_us(50); // Finish slot
    return bit;
}

static void onewire_write_byte(uint8_t data) {
    for (int i = 0; i < 8; i++) {
        onewire_write_bit(data & 0x01);
        data >>= 1;
    }
}

static uint8_t onewire_read_byte(void) {
    uint8_t data = 0;
    for (int i = 0; i < 8; i++) {
        if (onewire_read_bit()) {
            data |= (1 << i);
        }
    }
    return data;
}

void temperature_manager_update(void)
{
    if (onewire_reset()) {
        onewire_write_byte(0xCC); // Skip ROM
        onewire_write_byte(0x44); // Convert T
        
        // Wait for conversion (750ms for 12-bit)
        osDelay(800); // 800ms yield to RTOS instead of blocking
        
        if (onewire_reset()) {
            onewire_write_byte(0xCC); // Skip ROM
            onewire_write_byte(0xBE); // Read Scratchpad
            
            uint8_t lsb = onewire_read_byte();
            uint8_t msb = onewire_read_byte();
            
            int16_t raw_temp = (msb << 8) | lsb;
            float temp_c = (float)raw_temp / 16.0f;
            if (temp_c == 85.0f) {
                printf("DS18B20 Temp: 85.00 C (Power-on default ignored)\r\n");
                // Do not update current_temperature
            } else {
                current_temperature = temp_c;
                printf("DS18B20 Temp: %.2f C\r\n", (double)current_temperature);
            }
        } else {
            printf("DS18B20 error: no presence after conversion\r\n");
        }
    } else {
        printf("DS18B20 error: sensor not found\r\n");
    }
}

float temperature_manager_get_temperature(void)
{
    return current_temperature;
}
/* ===== END EXTERNAL DS18B20 SENSOR ===== */


/* ===== ACTIVE SENSOR: ONBOARD SI7021 ===== */
/*
#include "sl_si91x_si70xx.h"
#include "sl_si91x_i2c.h"
#include "sl_i2c_instances.h"

void temperature_manager_init(void)
{
    // Initialize the I2C block (configures peripheral but does not enable it)
    sl_i2c_status_t i2c_status = sl_i2c_driver_init(SL_I2C2, &sl_i2c_i2c2_config);
    if (i2c_status != SL_I2C_SUCCESS) {
        printf("Si7021 I2C2 init failed: %d\r\n", i2c_status);
    } else {
        printf("Si7021 I2C2 init successful\r\n");
    }

    // MANDATORY: Configure FIFO thresholds to actually enable the I2C peripheral hardware
    sl_i2c_status_t fifo_status = sl_i2c_driver_configure_fifo_threshold(SL_I2C2, 0, 0);
    if (fifo_status != SL_I2C_SUCCESS) {
        printf("Si7021 I2C2 FIFO config failed: %d\r\n", fifo_status);
    }

    sl_status_t status = sl_si91x_si70xx_init(SL_I2C2, 0x40, SL_EID_SECOND_BYTE);
    if (status != SL_STATUS_OK) {
        printf("Si7021 init failed: %lu\r\n", status);
    } else {
        printf("Si7021 init successful\r\n");
    }
}

void temperature_manager_update(void)
{
    int32_t temp_data = 0;
    sl_status_t status = sl_si91x_si70xx_measure_temperature(SL_I2C2, 0x40, &temp_data);
    if (status == SL_STATUS_OK) {
        if (temp_data > 1000 || temp_data < -1000) {
            current_temperature = (float)temp_data / 1000.0f;
        } else {
            current_temperature = (float)temp_data;
        }
    } else {
        printf("Si7021 measure temp failed: %lu\r\n", status);
    }
}

float temperature_manager_get_temperature(void)
{
    return current_temperature;
}
*/
/* ===== END ACTIVE SENSOR: ONBOARD SI7021 ===== */