#pragma once
#include <stdbool.h>
void io_init(void);
int io_vm_mv(void);       /* motor supply, mV; -1 = the reading failed */
int io_i_mv(void);        /* driver current output, mV at the pin */
void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* print to the USB console */
