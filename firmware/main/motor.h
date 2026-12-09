#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Brushed motor through the DRV8874 (PWM on EN, direction on PH), position from the two hall sensors (quadrature, by interrupt).
 * Position counts up towards OPEN. 0 = closed, cfg()->travel = open, once calibrated. */
typedef struct {
    const char *state;      /* idle, moving, braking */
    int32_t pos, target, travel;
    float pct, duty, speed; /* speed in counts per second */
    int ma, ma_peak, hall_a, hall_b;
    uint32_t hall_err;
    bool moving, calibrated, asleep;
    char last[96];          /* how the last move ended */
} motor_status_t;

void motor_init(void);
void motor_status(motor_status_t *s);
const char *motor_goto(int32_t counts);     /* returns NULL or the reason it was refused */
const char *motor_goto_pct(float pct);
const char *motor_jog(int32_t delta);
void motor_stop(const char *why);
const char *motor_cal(const char *what);    /* "closed": here is 0 %; "open": here is 100 %; "clear" */
bool motor_busy(void);
