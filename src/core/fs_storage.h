#ifndef FS_STORAGE_H
#define FS_STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_config.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct
{
  char name[CTAN_NAME_MAX_LEN];
  uint32_t size_bytes;
} FsFileEntry;

bool fs_storage_init(void);
bool fs_storage_is_ready(void);
void fs_storage_get_stats(uint32_t *total_kb, uint32_t *used_kb, uint32_t *free_kb);
int fs_storage_list_ctan(FsFileEntry *out_list, int max_count);
size_t fs_storage_get_ctan_size(const char *name);
bool fs_storage_read_ctan(const char *name, uint8_t *dst, size_t max_bytes, size_t *out_bytes);
bool fs_storage_delete_ctan(const char *name);
bool fs_storage_write_begin(const char *name);
bool fs_storage_write_chunk(const uint8_t *data, size_t len);
void fs_storage_write_end(bool keep_file);

#ifdef __cplusplus
}
#endif

#endif
