#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
/* Every tunable of the firmware. One line per setting: type, name (also its key in flash, 15 characters at most), default,
 * lowest, highest, description shown by the USB command "show". Each setting is stored under its own key, so adding one later
 * leaves the stored ones untouched. */
#define SETTINGS(X) \
    X(U16, pwm_hz, 20000, 1000, 40000, "Motor PWM frequency, Hz") \
    X(U8, run_duty, 100, 5, 100, "Power while travelling, %") \
    X(U8, start_duty, 15, 0, 100, "Power at the first instant of a move, %") \
    X(U8, slow_duty, 30, 5, 100, "Power on arrival at the target, %") \
    X(U16, ramp_ms, 800, 0, 10000, "Time to ramp from 0 to 100 % power, ms") \
    X(I32, slow_counts, 25, 0, 100000, "Start slowing down this many hall counts before the target (free motor: 50 counts per second at full power)") \
    X(BOOL, invert_dir, 0, 0, 1, "Swap the motor direction") \
    X(BOOL, invert_hall, 0, 0, 1, "Swap the counting direction of the hall sensors") \
    X(BOOL, reversed, 0, 0, 1, "Swap open and close (the same switch as bit 0 of the Matter window covering Mode attribute)") \
    X(I32, travel, 0, 0, 100000000, "Hall counts from closed (0 %) to open (100 %); set with the USB command 'open'") \
    X(BOOL, calibrated, 0, 0, 1, "Travel is set") \
    X(U16, ipropi_mv_a, 1080, 100, 5000, "Current measurement: millivolts per amp (R30 = 2.4k gives 1080)") \
    X(U16, stall_ma, 1500, 100, 3000, "Stalled when the current stays above this, mA") \
    X(U16, stall_ms, 300, 20, 5000, "... for this long, ms") \
    X(U16, hall_timeout_ms, 400, 50, 5000, "Stalled when no hall count arrives for this long while driven, ms") \
    X(U16, start_grace_ms, 1000, 0, 10000, "No stall check during this time after a start, ms") \
    X(U16, max_run_s, 60, 1, 600, "Longest single run, s") \
    X(U16, sleep_after_ms, 600, 100, 10000, "Brake this long after a stop, then put the driver to sleep, ms") \
    X(U16, nfault_ms, 300, 20, 5000, "Driver fault line low this long while driven = fault, ms") \
    X(FLT, min_volts, 18.0, 4.0, 22.0, "The motor runs only when the supply is at least this, V") \
    X(BOOL, allow_low_v, 0, 0, 1, "Run the motor even below that voltage (slower; charger without 20 V)") \
    X(BOOL, led_idle, 0, 0, 1, "LED on while idle") \
    X(U16, pair_window_s, 300, 30, 900, "Open for Matter pairing this long after the last pairing is removed, s") \
    X(U16, btn_reset_ms, 10000, 3000, 60000, "Button held this long removes the Matter pairing and the Wi-Fi settings, ms") \
    X(U16, report_ms, 1000, 200, 10000, "Position report interval to Matter while moving, ms") \
    X(BOOL, wall_enable, 0, 0, 1, "Use the wall-switch pads (OPEN / CLOSE to GND)")

typedef char T_STR[32];
typedef uint8_t T_U8;
typedef uint16_t T_U16;
typedef int32_t T_I32;
typedef bool T_BOOL;
typedef float T_FLT;
typedef struct {
#define X(t, n, d, lo, hi, desc) T_##t n;
    SETTINGS(X)
#undef X
} settings_t;

typedef enum { K_STR, K_U8, K_U16, K_I32, K_BOOL, K_FLT } kind_t;
typedef struct { const char *name; kind_t kind; size_t off; double lo, hi; const char *desc; double defnum; const char *defstr; } field_t;
extern const field_t FIELDS[];
extern const int NFIELDS;

void settings_init(void);
settings_t *cfg(void);
void settings_text(const field_t *f, char *out, size_t len);        /* current value as text */
bool settings_set(const char *name, const char *text);              /* set from text (clamped) and store; false = unknown name */
void settings_store(const char *name);                              /* store one setting after changing it in cfg() */
/* small values outside the settings table (the position) */
bool nv_get(const char *ns, const char *k, char *v, size_t len);
void nv_set(const char *ns, const char *k, const char *v);
int32_t nv_get_i32(const char *ns, const char *k, int32_t def);
void nv_set_i32(const char *ns, const char *k, int32_t v);
