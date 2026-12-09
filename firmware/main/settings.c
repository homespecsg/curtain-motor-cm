#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "settings.h"

#define DN_STR(d) 0
#define DS_STR(d) d
#define DN_U8(d) d
#define DS_U8(d) NULL
#define DN_U16(d) d
#define DS_U16(d) NULL
#define DN_I32(d) d
#define DS_I32(d) NULL
#define DN_BOOL(d) d
#define DS_BOOL(d) NULL
#define DN_FLT(d) d
#define DS_FLT(d) NULL
const field_t FIELDS[] = {
#define X(t, n, d, lo, hi, desc) {#n, K_##t, offsetof(settings_t, n), lo, hi, desc, DN_##t(d), DS_##t(d)},
    SETTINGS(X)
#undef X
};
const int NFIELDS = sizeof FIELDS / sizeof FIELDS[0];
static settings_t s;
#define NS "curtain"

settings_t *cfg(void) { return &s; }

static void put_num(const field_t *f, double v)
{
    void *p = (char *)&s + f->off;
    if (v < f->lo) v = f->lo;
    if (v > f->hi) v = f->hi;
    switch (f->kind) {
    case K_U8: *(uint8_t *)p = (uint8_t)v; break;
    case K_U16: *(uint16_t *)p = (uint16_t)v; break;
    case K_I32: *(int32_t *)p = (int32_t)v; break;
    case K_BOOL: *(bool *)p = v != 0; break;
    case K_FLT: *(float *)p = (float)v; break;
    default: break;
    }
}

void settings_text(const field_t *f, char *out, size_t len)
{
    void *p = (char *)&s + f->off;
    switch (f->kind) {
    case K_STR: snprintf(out, len, "%s", (char *)p); break;
    case K_U8: snprintf(out, len, "%u", *(uint8_t *)p); break;
    case K_U16: snprintf(out, len, "%u", *(uint16_t *)p); break;
    case K_I32: snprintf(out, len, "%d", (int)*(int32_t *)p); break;
    case K_BOOL: snprintf(out, len, "%d", *(bool *)p); break;
    case K_FLT: snprintf(out, len, "%.2f", *(float *)p); break;
    }
}

static const field_t *find(const char *name)
{
    for (int i = 0; i < NFIELDS; i++) if (!strcmp(FIELDS[i].name, name)) return &FIELDS[i];
    return NULL;
}

void settings_store(const char *name)
{
    const field_t *f = find(name);
    if (!f) return;
    char t[40]; settings_text(f, t, sizeof t);
    nv_set(NS, f->name, t);
}

bool settings_set(const char *name, const char *text)
{
    const field_t *f = find(name);
    if (!f) return false;
    if (f->kind == K_STR) { if (!text[0]) return true; snprintf((char *)&s + f->off, sizeof(T_STR), "%s", text); }
    else put_num(f, atof(text));
    settings_store(name);
    return true;
}

#define PART "cfg"

void settings_init(void)
{
    esp_err_t e = nvs_flash_init_partition(PART);
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase_partition(PART); nvs_flash_init_partition(PART); }
    for (int i = 0; i < NFIELDS; i++) {
        const field_t *f = &FIELDS[i];
        char t[40];
        if (f->kind == K_STR) snprintf((char *)&s + f->off, sizeof(T_STR), "%s", f->defstr); else put_num(f, f->defnum);
        if (nv_get(NS, f->name, t, sizeof t)) { if (f->kind == K_STR) snprintf((char *)&s + f->off, sizeof(T_STR), "%s", t); else put_num(f, atof(t)); }
    }
}

bool nv_get(const char *ns, const char *k, char *v, size_t len)
{
    nvs_handle_t h; v[0] = 0;
    if (nvs_open_from_partition("cfg", ns, NVS_READONLY, &h) != ESP_OK) return false;
    esp_err_t e = nvs_get_str(h, k, v, &len); nvs_close(h);
    return e == ESP_OK && v[0];
}

void nv_set(const char *ns, const char *k, const char *v)
{
    nvs_handle_t h;
    if (nvs_open_from_partition("cfg", ns, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, k, v); nvs_commit(h); nvs_close(h);
}

int32_t nv_get_i32(const char *ns, const char *k, int32_t def)
{
    nvs_handle_t h; int32_t v = def;
    if (nvs_open_from_partition("cfg", ns, NVS_READONLY, &h) != ESP_OK) return def;
    nvs_get_i32(h, k, &v); nvs_close(h);
    return v;
}

void nv_set_i32(const char *ns, const char *k, int32_t v)
{
    nvs_handle_t h;
    if (nvs_open_from_partition("cfg", ns, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_i32(h, k, v); nvs_commit(h); nvs_close(h);
}
