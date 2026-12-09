#pragma once
#include <stdbool.h>
/* Supply check: what the charger offers and gives (PD chip HUSB238 over I2C) and the measured motor supply. */
void power_init(void);
void power_poll(void);            /* call about once a second */
bool power_ok(void);              /* the motor may run */
float power_volts(void);          /* measured motor supply */
const char *power_text(void);     /* one line: contract, offers, verdict */
int power_contract_v(void);       /* negotiated voltage, 0 = none / no answer */
