/* Curtain motor controller, board cm v0.1: basic firmware.
 * Matter window covering over Wi-Fi (matter_ctl.cpp): open, close, stop, go to a position, swap direction.
 * The motor is off at start and moves only on a command (Matter, cap button, wall switch, USB console).
 * Setting up is done over the USB console (type "help" for the list); there is no web page and no network update. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "board.h"
#include "settings.h"
#include "io.h"
#include "power.h"
#include "motor.h"
#include "matter_ctl.h"

static void say(const char *e, const char *ok) { out("%s\n", e ? e : ok); }

/* percent open as the user sees it: mirrored when open and close are swapped (setting "reversed") */
static const char *go_user(float pct) { return motor_goto_pct(cfg()->reversed ? 100.0f - pct : pct); }

static void usb_line(char *line)
{
    char k[24], v[40];
    if (!strcmp(line, "status")) {
        motor_status_t m; motor_status(&m);
        out("state %s, position %d of %d counts%s, last move: %s\n", m.state, (int)m.pos, (int)m.travel, m.calibrated ? "" : " (ends not set)", m.last);
        out("%s\nMatter: %s\n", power_text(), matter_commissioned() ? "paired" : "not paired");
    } else if (!strcmp(line, "show")) {
        for (int i = 0; i < NFIELDS; i++) { settings_text(&FIELDS[i], v, sizeof v); out("  %-16s %-8s %s\n", FIELDS[i].name, v, FIELDS[i].desc); }
    } else if (sscanf(line, "set %23s %39s", k, v) == 2) {
        if (!settings_set(k, v)) { out("no setting called %s\n", k); return; }
        for (int i = 0; i < NFIELDS; i++) if (!strcmp(FIELDS[i].name, k)) { settings_text(&FIELDS[i], v, sizeof v); out("%s = %s\n", k, v); }
    } else if (!strncmp(line, "jog ", 4)) say(motor_jog(atoi(line + 4)), "moving");
    else if (!strncmp(line, "go ", 3)) say(go_user(atof(line + 3)), "moving");
    else if (!strcmp(line, "stop")) motor_stop("USB");
    else if (!strcmp(line, "closed") || !strcmp(line, "open") || !strcmp(line, "clear")) say(motor_cal(line), "done");
    else if (!strcmp(line, "reset")) { out("removing the Matter pairing and the Wi-Fi network\n"); matter_factory_reset(); }
    else if (line[0]) out("commands:\n  status\n  show                  all settings\n  set <name> <value>\n  jog <counts>          move by hall counts (negative = towards closed)\n"
                          "  closed                this position is 0 %%\n  open                  this position is 100 %%\n  clear                 forget both ends\n"
                          "  go <percent>          0 = closed, 100 = open (follows the setting \"reversed\"; jog, closed and open do not)\n  stop\n  reset                 remove the Matter pairing and the Wi-Fi network\n");
}

static void usb_task(void *a)
{
    char line[80]; int n = 0;
    while (1) {
        int c = getchar();
        if (c == EOF) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
        if (c == '\n' || c == '\r') { line[n] = 0; n = 0; usb_line(line); }
        else if (n < (int)sizeof line - 1) line[n++] = c;
    }
}

/* LED: moving = fast blink; supply not good for the motor = two flashes every 2 s; last move ended in a stall or stop = three
 * flashes every 2 s until the next move; not paired = slow blink; otherwise on or off as set. */
static bool led_pattern(int t100, bool moving, bool fault, bool waiting)
{
    if (moving) return t100 & 1;
    if (!power_ok()) { int p = t100 % 20; return p == 0 || p == 3; }
    if (fault) { int p = t100 % 20; return p == 0 || p == 3 || p == 6; }
    if (waiting) return (t100 % 10) < 5;
    return cfg()->led_idle;
}

void app_main(void)
{
    settings_init();
    io_init();
    motor_init();           /* driver asleep, PWM 0 */
    power_init();
    const esp_app_desc_t *d = esp_app_get_description();
    out("curtain basic firmware %s %s, reset reason %d\n", d->date, d->time, (int)esp_reset_reason());
    matter_start();         /* owns Wi-Fi; the network comes from Matter pairing */
    xTaskCreate(usb_task, "usb", 4096, NULL, 3, NULL);

    int t = 0, btn_ms = 0, toggle = 1;
    bool btn_was = false, wo_was = false, wc_was = false;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(100));
        t++;
        if (t % 10 == 0) power_poll();
        motor_status_t m; motor_status(&m);
        bool fault = !strncmp(m.last, "STALL", 5) || !strncmp(m.last, "STOPPED", 7);
        gpio_set_level(PIN_LED, led_pattern(t, m.moving, fault, !matter_commissioned()));
        /* tell Matter: at every start and stop, and at the report interval while moving */
        static bool was_moving, was_rev; static int since; static int32_t pub_pos = INT32_MIN;
        since += 100;
        if (m.moving != was_moving || cfg()->reversed != was_rev || (m.moving && since >= cfg()->report_ms) || (!m.moving && m.pos != pub_pos && since >= 2000)) {
            was_moving = m.moving; was_rev = cfg()->reversed; since = 0; pub_pos = m.pos; matter_publish();
        }

        /* cap button: short press = stop if moving, else open / close in turn; held for btn_reset_ms = remove pairing and Wi-Fi */
        bool btn = gpio_get_level(PIN_BTN) == 0;
        if (btn) {
            btn_ms += 100;
            if (btn_ms == cfg()->btn_reset_ms / 100 * 100) { out("button: held %d ms, removing the Matter pairing and the Wi-Fi network\n", btn_ms); matter_factory_reset(); }
        } else {
            if (btn_was && btn_ms < 1500) {
                const char *e = NULL;
                if (m.moving) motor_stop("button");
                else { toggle = !toggle; e = go_user(toggle ? 100 : 0); }
                out("button: %s\n", m.moving ? "stop" : e ? e : toggle ? "open" : "close");
            }
            btn_ms = 0;
        }
        btn_was = btn;
        if (cfg()->wall_enable) {
            bool wo = gpio_get_level(PIN_SW_OPEN) == 0, wc = gpio_get_level(PIN_SW_CLOSE) == 0;
            if (wo && !wo_was) { if (m.moving) motor_stop("wall switch"); else go_user(100); }
            if (wc && !wc_was) { if (m.moving) motor_stop("wall switch"); else go_user(0); }
            wo_was = wo; wc_was = wc;
        }
    }
}
