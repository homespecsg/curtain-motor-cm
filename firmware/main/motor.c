#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_timer.h"
#include "esp_attr.h"
#include "board.h"
#include "settings.h"
#include "io.h"
#include "power.h"
#include "motor.h"

#define TICK_MS 5
enum { M_IDLE, M_GOTO, M_BRAKE };

static volatile int32_t raw;            /* quadrature count as the sensors deliver it */
static volatile uint32_t hall_err;
static volatile uint8_t hstate;
static int32_t offset;                  /* position = sign * raw + offset */
static int mode = M_IDLE, dir;
static int32_t target;
static float duty;                      /* % */
static int64_t t_start, t_last_count, t_over, t_nfault, t_brake;
static int32_t pos_start, pos_seen;
static float i_ma, speed;
static int ma_peak;
static bool asleep = true;
static char last[96] = "none since start";
static volatile int req;                /* request from other tasks: 0 none, 1 stop */
static volatile int pend;               /* start request, carried out by the motor task: 0 none, M_GOTO */
static volatile int32_t pend_target;
static char req_why[48];
static int32_t saved_pos;
static int64_t t_idle_change;

static void IRAM_ATTR hall_isr(void *arg)
{
    static const int8_t T[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
    uint8_t now = (gpio_get_level(PIN_HALL1) << 1) | gpio_get_level(PIN_HALL2);
    int8_t d = T[(hstate << 2) | now];
    if (now != hstate && d == 0) hall_err++;     /* both changed at once: a count was missed */
    raw += d;
    hstate = now;
}

static int32_t pos(void) { return (cfg()->invert_hall ? -raw : raw) + offset; }
static void set_pos(int32_t p) { offset = p - (cfg()->invert_hall ? -raw : raw); }

static void apply(float d)
{
    if (d < 0) d = 0;
    if (d > 100) d = 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, (uint32_t)(d * 1023 / 100));
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void save_pos(bool moving)
{
    nv_set_i32("pos", "p", pos());
    nv_set_i32("pos", "mv", moving);
    saved_pos = pos();
}

static void start(int m, int d, int32_t tgt)
{
    dir = d; target = tgt; mode = m;
    gpio_set_level(PIN_DRV_PH, ((d > 0) ^ cfg()->invert_dir) ? 1 : 0);
    if (asleep) { gpio_set_level(PIN_NSLEEP, 1); asleep = false; vTaskDelay(pdMS_TO_TICKS(3)); }
    duty = cfg()->start_duty;
    t_start = t_last_count = esp_timer_get_time();
    t_over = t_nfault = 0;
    pos_start = pos_seen = pos();
    ma_peak = 0;
    nv_set_i32("pos", "mv", 1);
    apply(duty);
}

static void finish(const char *why)
{
    apply(0);                               /* EN low = both low sides on: the motor is braked */
    duty = 0;
    int64_t now = esp_timer_get_time();
    snprintf(last, sizeof last, "%s at %d after %.1f s, peak %d mA", why, (int)pos(), (now - t_start) / 1e6, ma_peak);
    out("motor: %s (from %d, target %d)\n", last, (int)pos_start, (int)target);
    mode = M_BRAKE; t_brake = now;
}

static void tick(void)
{
    const settings_t *c = cfg();
    int64_t now = esp_timer_get_time();
    static int64_t t_speed; static int32_t p_speed;
    int32_t p = pos();
    i_ma += (io_i_mv() * 1000.0f / c->ipropi_mv_a - i_ma) * 0.3f;
    if (now - t_speed >= 50000) { speed += ((p - p_speed) * 1e6f / (now - t_speed) - speed) * 0.5f; t_speed = now; p_speed = p; }
    if (mode == M_GOTO) {
        if ((int)i_ma > ma_peak) ma_peak = (int)i_ma;
        if (p != pos_seen) { pos_seen = p; t_last_count = now; }
        int32_t ahead = (target - p) * dir;
        const char *end = NULL;
        if (req == 1) end = req_why;
        else if (ahead <= 0) end = "arrived";
        else if (!power_ok()) end = "STOPPED: supply too low";
        else if (now - t_start > (int64_t)c->max_run_s * 1000000) end = "STOPPED: longest run time reached";
        else if (now - t_start > (int64_t)c->start_grace_ms * 1000) {
            if (i_ma > c->stall_ma) { if (!t_over) t_over = now; else if (now - t_over > (int64_t)c->stall_ms * 1000) end = "STALL: current too high"; } else t_over = 0;
            if (now - t_last_count > (int64_t)c->hall_timeout_ms * 1000) end = "STALL: no hall counts";
            if ((p - pos_start) * dir < -40) end = "STOPPED: position counts backwards (change 'invert_hall' or 'invert_dir')";
        }
        if (!end) {
            if (!gpio_get_level(PIN_NFAULT)) { if (!t_nfault) t_nfault = now; else if (now - t_nfault > (int64_t)c->nfault_ms * 1000) end = "STOPPED: driver reports a fault"; } else t_nfault = 0;
        }
        if (end) {
            req = 0;
            finish(end);
        } else {
            float top = c->run_duty, want = top;
            if (c->slow_counts > 0 && ahead < c->slow_counts && c->slow_duty < top) want = c->slow_duty + (top - c->slow_duty) * ahead / c->slow_counts;
            float step = c->ramp_ms ? 100.0f * TICK_MS / c->ramp_ms : 100;
            if (duty < want) { duty += step; if (duty > want) duty = want; } else if (duty > want) { duty -= step; if (duty < want) duty = want; }
            apply(duty);
        }
    } else if (mode == M_BRAKE) {
        req = 0;
        if (now - t_brake > (int64_t)c->sleep_after_ms * 1000 && fabsf(speed) < 1) {
            gpio_set_level(PIN_NSLEEP, 0); asleep = true;
            mode = M_IDLE; save_pos(false); t_idle_change = 0;
        }
    } else {
        req = 0;
        if (pend) { int32_t t = pend_target; pend = 0; if (t != p) start(M_GOTO, t > p ? 1 : -1, t); return; }
        /* idle: the hall sensors stay powered, so a curtain pulled by hand is still counted; store the new position once it rests */
        if (p != saved_pos) { if (p != pos_seen) { pos_seen = p; t_idle_change = now; } else if (t_idle_change && now - t_idle_change > 3000000) save_pos(false); }
    }
}

static void task(void *a)
{
    TickType_t w = xTaskGetTickCount();
    while (1) { tick(); vTaskDelayUntil(&w, pdMS_TO_TICKS(TICK_MS)); }
}

/* Requests from Matter, the button, the wall switch or the USB console. They only set what the motor task acts on. */
static const char *begin(int m, int32_t tgt)
{
    if (mode != M_IDLE && mode != M_BRAKE) return "busy: stop first";
    if (mode == M_BRAKE || pend) return "busy: still stopping";
    if (!power_ok()) return "refused: supply too low for the motor (see the power line)";
    int32_t p = pos();
    if (tgt == p) return NULL;
    pend_target = tgt; pend = m;
    return NULL;
}

const char *motor_goto(int32_t counts) { return begin(M_GOTO, counts); }

const char *motor_goto_pct(float pct)
{
    if (!cfg()->calibrated) return "refused: not calibrated yet";
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return begin(M_GOTO, (int32_t)lroundf(cfg()->travel * pct / 100));
}

const char *motor_jog(int32_t delta) { return begin(M_GOTO, pos() + delta); }

void motor_stop(const char *why)
{
    if (mode == M_GOTO) { snprintf(req_why, sizeof req_why, "stopped (%s)", why); req = 1; }
}

const char *motor_cal(const char *what)
{
    if (mode != M_IDLE) return "busy";
    if (!strcmp(what, "closed")) { set_pos(0); save_pos(false); out("motor: this position is now 0 %% (closed)\n"); return NULL; }
    if (!strcmp(what, "open")) {
        if (pos() <= 0) return "refused: the open end must lie above 0 (set 'closed' first, then move towards open)";
        cfg()->travel = pos(); cfg()->calibrated = true; settings_store("travel"); settings_store("calibrated");
        out("motor: this position is now 100 %% (open), travel %d counts\n", (int)cfg()->travel); return NULL;
    }
    if (!strcmp(what, "clear")) { cfg()->calibrated = false; cfg()->travel = 0; settings_store("travel"); settings_store("calibrated"); return NULL; }
    return "unknown";
}

bool motor_busy(void) { return mode != M_IDLE || pend; }

void motor_status(motor_status_t *s)
{
    const settings_t *c = cfg();
    s->state = mode == M_IDLE ? "idle" : mode == M_BRAKE ? "braking" : "moving";
    s->pos = pos(); s->target = target; s->travel = c->travel; s->calibrated = c->calibrated;
    s->pct = c->calibrated && c->travel > 0 ? 100.0f * s->pos / c->travel : -1;
    s->duty = duty; s->speed = speed; s->ma = (int)i_ma; s->ma_peak = ma_peak;
    s->hall_a = gpio_get_level(PIN_HALL1); s->hall_b = gpio_get_level(PIN_HALL2); s->hall_err = hall_err;
    s->moving = mode == M_GOTO; s->asleep = asleep;
    strlcpy(s->last, last, sizeof s->last);
}

void motor_init(void)
{
    /* driver asleep and PWM at 0 before anything else */
    gpio_set_level(PIN_NSLEEP, 0);
    gpio_config_t o = {.pin_bit_mask = (1ULL << PIN_NSLEEP) | (1ULL << PIN_DRV_PH), .mode = GPIO_MODE_OUTPUT};
    gpio_config(&o);
    gpio_set_level(PIN_NSLEEP, 0);
    ledc_timer_config_t tc = {.speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_0, .duty_resolution = LEDC_TIMER_10_BIT, .freq_hz = cfg()->pwm_hz, .clk_cfg = LEDC_AUTO_CLK};
    ledc_timer_config(&tc);
    ledc_channel_config_t lc = {.gpio_num = PIN_DRV_EN, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0};
    ledc_channel_config(&lc);
    gpio_config_t in = {.pin_bit_mask = (1ULL << PIN_NFAULT) | (1ULL << PIN_HALL1) | (1ULL << PIN_HALL2), .mode = GPIO_MODE_INPUT, .intr_type = GPIO_INTR_DISABLE};
    gpio_config(&in);
    hstate = (gpio_get_level(PIN_HALL1) << 1) | gpio_get_level(PIN_HALL2);
    gpio_install_isr_service(0);
    gpio_set_intr_type(PIN_HALL1, GPIO_INTR_ANYEDGE); gpio_set_intr_type(PIN_HALL2, GPIO_INTR_ANYEDGE);
    gpio_isr_handler_add(PIN_HALL1, hall_isr, NULL); gpio_isr_handler_add(PIN_HALL2, hall_isr, NULL);
    set_pos(nv_get_i32("pos", "p", 0));
    saved_pos = pos();
    if (nv_get_i32("pos", "mv", 0)) out("motor: power was lost during a move: the stored position %d may be off\n", (int)pos());
    xTaskCreatePinnedToCore(task, "motor", 4096, NULL, 10, NULL, 1);
}
