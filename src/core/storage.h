#ifndef STORAGE_H
#define STORAGE_H

#include <stdbool.h>
#include "core/app_state.h"

#ifdef __cplusplus
extern "C"
{
#endif

bool storage_init(void);
void storage_load_state(AppState *state);
void storage_save_state(const AppState *state);
void storage_reset_all(void);

#ifdef __cplusplus
}
#endif

#endif
