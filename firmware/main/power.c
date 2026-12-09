#include <stdio.h>
#include <string.h>
#include "driver/i2c_master.h"
#include "board.h"
#include "settings.h"
#include "io.h"
#include "power.h"

static const int VOLT[] = {0, 5, 9, 12, 15, 18, 20};
static const char *AMP[] = {"0.5", "0.7", "1.0", "1.25", "1.5", "1.75", "2.0", "2.25", "2.5", "2.75", "3.0", "3.25", "3.5", "4.0", "4.5", "5.0"};
static i2c_master_dev_handle_t pd;
static char text[320] = "not read yet", last[200];
static float volts;
static int contract;
static bool ok;

void power_init(void)
{
    i2c_master_bus_handle_t bus = NULL;
    i2c_master_bus_config_t bcfg = {.i2c_port = I2C_NUM_0, .sda_io_num = PIN_SDA, .scl_io_num = PIN_SCL, .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7};
    i2c_new_master_bus(&bcfg, &bus);
    i2c_device_config_t dcfg = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = HUSB238_ADDR, .scl_speed_hz = 100000};
    i2c_master_bus_add_device(bus, &dcfg, &pd);
    power_poll();
}

void power_poll(void)
{
    long s = 0; int got = 0;
    static int failed, low_polls = 1;      /* at the start the first low reading already blocks */
    for (int i = 0; i < 8; i++) { int v = io_vm_mv(); if (v >= 0) { s += v; got++; } }
    if (got) volts = s / got / 1000.0f;                 /* no valid reading: keep the last value */
    else if (failed++ % 60 == 0) out("power: the supply reading failed (%d times so far), last value %.1f V kept\n", failed, volts);
    uint8_t reg = 0, r[10] = {0};
    char offers[80] = "";
    bool has20 = false, answered = i2c_master_transmit_receive(pd, &reg, 1, r, 10, 100) == ESP_OK;
    contract = 0;
    if (answered) {
        int v = r[0] >> 4;
        contract = v <= 6 ? VOLT[v] : 0;
        for (int i = 0, w = 0; i < 6; i++)
            if (r[2 + i] & 0x80) { w += snprintf(offers + w, sizeof offers - w, " %d V/%s A", VOLT[i + 1], AMP[r[2 + i] & 15]); if (i == 5) has20 = true; }
    }
    /* one low reading does not stop the motor: it must be low on two polls in a row (2 s) */
    low_polls = volts >= cfg()->min_volts ? 0 : low_polls + 1;
    bool enough = low_polls < 2;
    if (low_polls == 1) out("power: supply read %.1f V once (minimum %.1f V), waiting for the next reading\n", volts, cfg()->min_volts);
    ok = enough || cfg()->allow_low_v;
    const char *verdict = enough ? "ok" : cfg()->allow_low_v ? "LOW, motor allowed by setting (runs slower)"
                          : !answered ? "MOTOR BLOCKED: supply too low and the PD chip does not answer"
                          : (!has20 && offers[0]) ? "MOTOR BLOCKED: this charger does not offer 20 V; use a USB-C PD charger of 45 W or more"
                          : !offers[0] ? "MOTOR BLOCKED: not a PD charger (5 V only); use a USB-C PD charger of 45 W or more"
                          : "MOTOR BLOCKED: supply below the minimum";
    if (answered) snprintf(text, sizeof text, "supply %.1f V; charger contract %d V; offers:%s; %s", volts, contract, offers[0] ? offers : " none", verdict);
    else snprintf(text, sizeof text, "supply %.1f V; PD chip gives no answer; %s", volts, verdict);
    /* log only when something other than the measured value changes */
    char key[200]; snprintf(key, sizeof key, "%d%s%s", contract, offers, verdict);
    if (strcmp(key, last)) { strcpy(last, key); out("power: %s\n", text); }
}

bool power_ok(void) { return ok; }
float power_volts(void) { return volts; }
const char *power_text(void) { return text; }
int power_contract_v(void) { return contract; }
