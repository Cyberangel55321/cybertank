#ifndef OTA_MANAGER_H
#define OTA_MANAGER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

typedef enum
{
  OTA_IDLE = 0,
  OTA_RUNNING,
  OTA_VERIFYING,
  OTA_SUCCESS,
  OTA_FAILED
} OtaState;

typedef struct
{
  OtaState state;
  uint8_t percent;
  uint32_t written_bytes;
  uint32_t total_bytes;
  char active_slot[20];
  char target_slot[20];
  char message[48];
} OtaStatus;

void ota_manager_init(void);
void ota_manager_poll(uint32_t now_ms);
bool ota_manager_is_active(void);
bool ota_manager_begin_upload(uint32_t total_bytes);
bool ota_manager_write_chunk(const uint8_t *data, size_t len);
bool ota_manager_finish_upload(void);
void ota_manager_abort(const char *reason);
const OtaStatus *ota_manager_get_status(void);
const char *ota_manager_state_name(OtaState state);

#ifdef __cplusplus
}
#endif

#endif
