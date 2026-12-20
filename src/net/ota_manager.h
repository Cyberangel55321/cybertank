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

typedef enum
{
  OTA_CHECK_IDLE = 0,
  OTA_CHECK_BUSY,
  OTA_CHECK_OK,
  OTA_CHECK_ERR
} OtaCheckState;

typedef struct
{
  OtaState state;
  uint8_t percent;
  uint32_t written_bytes;
  uint32_t total_bytes;
  char active_slot[20];
  char target_slot[20];
  char message[48];
  OtaCheckState check_state;
  bool has_update;
  char remote_version[20];
  char remote_url[160];
  char remote_md5[36];
  char remote_notes[96];
  char check_msg[48];
} OtaStatus;

void ota_manager_init(void);
void ota_manager_poll(uint32_t now_ms);
bool ota_manager_is_active(void);
bool ota_manager_begin_upload(uint32_t total_bytes);
bool ota_manager_write_chunk(const uint8_t *data, size_t len);
bool ota_manager_finish_upload(void);
void ota_manager_abort(const char *reason);
bool ota_manager_check_remote(void);
bool ota_manager_start_remote(bool allow_same_version);
void ota_manager_get_status_copy(OtaStatus *out);
const OtaStatus *ota_manager_get_status(void);
const char *ota_manager_state_name(OtaState state);
const char *ota_manager_check_name(OtaCheckState state);

#ifdef __cplusplus
}
#endif

#endif
