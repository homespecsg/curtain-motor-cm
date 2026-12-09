#pragma once
/* Curtain motor board cm v0.1: ESP32-S3 pins (see ../../pins.md) */
#define PIN_BTN 0            /* cap button, also the boot pin */
#define ADC_VM ADC_CHANNEL_3 /* IO4: motor supply through 100k / 10k */
#define ADC_I ADC_CHANNEL_4  /* IO5: driver current output */
#define VM_DIVIDER 11
#define PIN_DRV_EN 6         /* PWM */
#define PIN_DRV_PH 7         /* direction */
#define PIN_SDA 8
#define PIN_SCL 9
#define PIN_LED 10
#define PIN_SW_OPEN 11
#define PIN_SW_CLOSE 12
#define PIN_NSLEEP 15
#define PIN_NFAULT 16
#define PIN_HALL1 17
#define PIN_HALL2 18
#define HUSB238_ADDR 0x08
