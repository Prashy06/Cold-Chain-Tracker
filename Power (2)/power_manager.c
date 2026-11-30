#include <stdio.h>
#include <stdbool.h>

#include "power_manager.h"

/*
 * POWER PLACEHOLDER MODE
 * ----------------------
 * The SiWG917 Dev Kit is powered from its normal USB/external supply.
 * There is no supercapacitor or resistor divider connected yet, so the
 * power/energy module is a temporary placeholder that does not block
 * the application.
 *
 *   1 = placeholder: fixed energy-OK value, no ADC hardware used
 *   0 = real ADC measurement (supercapacitor via GPIO_30 divider)
 *
 * Set POWER_PLACEHOLDER_MODE to 0 when the supercapacitor ADC
 * measurement is wired up. The ADC path is kept intact below so the
 * feature can be enabled without redesign.
 */
#define POWER_PLACEHOLDER_MODE 1

#if POWER_PLACEHOLDER_MODE

void power_manager_init(void)
{
    printf("Power manager initialized (placeholder)\r\n");
}

float power_manager_get_voltage(void)
{
    printf("Energy OK (placeholder)\r\n");
    return 3.3f;
}

#else /* !POWER_PLACEHOLDER_MODE */

#include "sl_si91x_adc.h"
#include "sl_adc_instances.h"
#include "sl_si91x_adc_common_config.h"
#include "rsi_debug.h"

/*
 * Clock configuration for FIFO mode (PS4 power state).
 */
#define PS4_SOC_FREQ          180000000
#define SOC_PLL_REF_FREQUENCY 40000000
#define DVISION_FACTOR        0

/*
 * ADC sample configuration.
 *
 * These values must match the generated Channel 1 configuration
 * (config/sl_si91x_adc_init_channel_1_config.h).
 */
#define CHANNEL_SAMPLE_LENGTH 1023
#define ADC_MAX_OP_VALUE      4095
#define ADC_DATA_CLEAR        0xF7FF
#define ADC_SIGN_BIT          0x0800
#define VREF_VALUE            3.3f
#define ADC_PING_BUFFER       0x0000A000

static volatile bool data_sample_complete_flag = false;
static int16_t adc_output[CHANNEL_SAMPLE_LENGTH];
static bool adc_ok = false;
static float last_voltage = 0.0f;
static uint8_t adc_channel = SL_ADC_CHANNEL_1;

static void power_adc_callback(uint8_t channel, uint8_t event)
{
    if ((event == SL_INTERNAL_DMA) && (channel == adc_channel))
    {
        data_sample_complete_flag = true;
    }
}

void power_manager_init(void)
{
    sl_adc_clock_config_t adc_clock_config;
    sl_status_t status;

    /* The generated sl_adc_channel_config does not select a channel;
     * it must be set by the application (as in the SDK examples). */
    sl_adc_channel_config.channel = SL_ADC_CHANNEL_1;
    adc_channel                  = SL_ADC_CHANNEL_1;
    sl_adc_channel_config.rx_buf[adc_channel]            = adc_output;
    sl_adc_channel_config.chnl_ping_address[adc_channel] = ADC_PING_BUFFER;
    sl_adc_channel_config.chnl_pong_address[adc_channel] =
        ADC_PING_BUFFER + sl_adc_channel_config.num_of_samples[adc_channel];

    adc_clock_config.soc_pll_clock           = PS4_SOC_FREQ;
    adc_clock_config.soc_pll_reference_clock = SOC_PLL_REF_FREQUENCY;
    adc_clock_config.division_factor         = DVISION_FACTOR;

    /* Clock configuration is required for FIFO mode. */
    if (sl_adc_config.operation_mode == SL_ADC_FIFO_MODE)
    {
        status = sl_si91x_adc_configure_clock(&adc_clock_config);
        if (status != SL_STATUS_OK)
        {
            printf("Power manager: ADC clock config failed (0x%08lX)\r\n",
                   (unsigned long)status);
            return;
        }
    }

    status = sl_si91x_adc_init(sl_adc_channel_config, sl_adc_config, VREF_VALUE);

    /* trim_efuse inside ADC init changes the clock frequency; without
     * re-initializing the UART the console output becomes garbage. */
    DEBUGINIT();

    if (status != SL_STATUS_OK)
    {
        printf("Power manager: ADC init failed (0x%08lX)\r\n",
               (unsigned long)status);
        return;
    }

    status = sl_si91x_adc_set_channel_configuration(sl_adc_channel_config, sl_adc_config);
    if (status != SL_STATUS_OK)
    {
        printf("Power manager: ADC channel config failed (0x%08lX)\r\n",
               (unsigned long)status);
        return;
    }

    status = sl_si91x_adc_register_event_callback(power_adc_callback);
    if (status != SL_STATUS_OK)
    {
        printf("Power manager: ADC callback registration failed (0x%08lX)\r\n",
               (unsigned long)status);
        return;
    }

    status = sl_si91x_adc_start(sl_adc_config);
    if (status != SL_STATUS_OK)
    {
        printf("Power manager: ADC start failed (0x%08lX)\r\n",
               (unsigned long)status);
        return;
    }

    adc_ok = true;
    printf("Power manager initialized\r\n");
}

float power_manager_get_voltage(void)
{
    uint32_t sample_length;
    uint32_t sum;
    float average;
    sl_status_t status;

    if (!adc_ok)
    {
        printf("ADC test reading (ADC not started)\r\n");
        return 0.0f;
    }

    /* Non-blocking: if the DMA has not completed a sample set yet,
     * return the last known voltage. */
    if (!data_sample_complete_flag)
    {
        return last_voltage;
    }
    data_sample_complete_flag = false;

    status = sl_si91x_adc_read_data(sl_adc_channel_config, adc_channel);
    if (status != SL_STATUS_OK)
    {
        printf("Power manager: ADC read failed (0x%08lX)\r\n",
               (unsigned long)status);
        return last_voltage;
    }

    /* Convert the two's-complement FIFO samples to 12-bit values and
     * average them. */
    sample_length = sl_adc_channel_config.num_of_samples[adc_channel];
    sum           = 0;
    for (uint32_t i = 0; i < sample_length; i++)
    {
        if (adc_output[i] & ADC_SIGN_BIT)
        {
            adc_output[i] = (int16_t)(adc_output[i] & ADC_DATA_CLEAR);
        }
        else
        {
            adc_output[i] = (int16_t)(adc_output[i] | ADC_SIGN_BIT);
        }
        sum += (uint32_t)adc_output[i];
    }

    average      = (float)sum / (float)sample_length;
    last_voltage = (average / (float)ADC_MAX_OP_VALUE) * VREF_VALUE;

    printf("ADC Raw = %lu\r\n", (unsigned long)average);
    printf("ADC Voltage = %.3f V\r\n", (double)last_voltage);

    return last_voltage;
}

#endif /* !POWER_PLACEHOLDER_MODE */



