#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "board.h"
#include "io.h"

static adc_oneshot_unit_handle_t adc;
static adc_cali_handle_t cali;
static bool have_cali;

/* every message goes to the USB console, with the time since the start */
void out(const char *fmt, ...)
{
    char b[400];
    int n = snprintf(b, sizeof b, "[%7.1f] ", esp_timer_get_time() / 1e6);
    va_list ap; va_start(ap, fmt);
    n += vsnprintf(b + n, sizeof b - n, fmt, ap); va_end(ap);
    if (n >= (int)sizeof b) n = sizeof b - 1;
    fwrite(b, 1, n, stdout);
}

static int adc_mv(adc_channel_t ch)
{
    int raw = 0, mv = 0;
    if (adc_oneshot_read(adc, ch, &raw) != ESP_OK) return -1;      /* read did not happen: the caller must not take it for 0 V */
    if (have_cali) adc_cali_raw_to_voltage(cali, raw, &mv); else mv = raw * 3100 / 4095;
    return mv;
}

int io_vm_mv(void) { int v = adc_mv(ADC_VM); return v < 0 ? -1 : v * VM_DIVIDER; }
int io_i_mv(void) { int v = adc_mv(ADC_I); return v < 0 ? 0 : v; }

void io_init(void)
{
    adc_oneshot_unit_init_cfg_t ucfg = {.unit_id = ADC_UNIT_1};
    adc_oneshot_new_unit(&ucfg, &adc);
    adc_oneshot_chan_cfg_t ccfg = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    adc_oneshot_config_channel(adc, ADC_VM, &ccfg);
    adc_oneshot_config_channel(adc, ADC_I, &ccfg);
    adc_cali_curve_fitting_config_t kcfg = {.unit_id = ADC_UNIT_1, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    have_cali = adc_cali_create_scheme_curve_fitting(&kcfg, &cali) == ESP_OK;
    gpio_config_t in = {.pin_bit_mask = (1ULL << PIN_BTN) | (1ULL << PIN_SW_OPEN) | (1ULL << PIN_SW_CLOSE), .mode = GPIO_MODE_INPUT, .pull_up_en = 1};
    gpio_config(&in);
    gpio_config_t led = {.pin_bit_mask = 1ULL << PIN_LED, .mode = GPIO_MODE_OUTPUT};
    gpio_config(&led);
}
