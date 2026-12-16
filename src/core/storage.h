#ifndef STORAGE_H
#define STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include "core/app_state.h"

#ifdef __cplusplus
extern "C"
{
#endif

bool storage_init(void);
void storage_load_state(AppState *state);
void storage_save_state(const AppState *state);
bool storage_load_wifi(char *ssid, size_t ssid_len, char *pass, size_t pass_len);
void storage_save_wifi(const char *ssid, const char *pass);
void storage_clear_wifi(void);
bool storage_load_location(char *city, size_t city_len, float *lat, float *lon);
void storage_save_location(const char *city, float lat, float lon);
void storage_clear_location(void);
void storage_reset_all(void);

#ifdef __cplusplus
}
#endif

#endif
