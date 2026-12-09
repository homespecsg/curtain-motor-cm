#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
void matter_start(void);
bool matter_commissioned(void);
void matter_factory_reset(void);    /* removes the pairing and the Wi-Fi network, restarts */
void matter_publish(void);          /* send position and movement to the paired controllers */
#ifdef __cplusplus
}
#endif
