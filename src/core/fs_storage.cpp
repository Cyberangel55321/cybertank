#include "core/fs_storage.h"

#include <FFat.h>
#include <stdio.h>
#include <string.h>
#include "net/ota_manager.h"

static bool g_fs_ready = false;
static File g_upload_file;
static char g_upload_path[64];

static bool sanitize_name(const char *in, char *out, size_t out_size)
{
  size_t pos = 0;

  if (in == NULL || out == NULL || out_size < 6)
    return false;

  while (*in != '\0' && pos < (out_size - 1))
  {
    char ch = *in++;
    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
        (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == '.')
      out[pos++] = ch;
  }
  out[pos] = '\0';
  if (pos == 0 || strstr(out, "..") != NULL)
    return false;
  return true;
}

static bool build_ctan_path(const char *name, char *path_out, size_t path_size)
{
  char safe[CTAN_NAME_MAX_LEN];

  if (!sanitize_name(name, safe, sizeof(safe)))
    return false;

  snprintf(path_out, path_size, "%s/%s", CTAN_DIR, safe);
  return true;
}

bool fs_storage_init(void)
{
  if (g_fs_ready)
    return true;

  if (!FFat.begin(true))
    return false;

  if (!FFat.exists(CTAN_DIR))
    FFat.mkdir(CTAN_DIR);

  g_fs_ready = true;
  return true;
}

bool fs_storage_is_ready(void)
{
  return g_fs_ready;
}

void fs_storage_get_stats(uint32_t *total_kb, uint32_t *used_kb, uint32_t *free_kb)
{
  uint32_t tot = 0;
  uint32_t used = 0;

  if (g_fs_ready)
  {
    tot = (uint32_t)(FFat.totalBytes() / 1024ULL);
    used = (uint32_t)(FFat.usedBytes() / 1024ULL);
  }

  if (total_kb != NULL)
    *total_kb = tot;
  if (used_kb != NULL)
    *used_kb = used;
  if (free_kb != NULL)
    *free_kb = (tot > used) ? (tot - used) : 0;
}

int fs_storage_list_ctan(FsFileEntry *out_list, int max_count)
{
  File dir;
  File f;
  int count = 0;

  if (!g_fs_ready || out_list == NULL || max_count <= 0)
    return 0;

  dir = FFat.open(CTAN_DIR);
  if (!dir || !dir.isDirectory())
    return 0;

  f = dir.openNextFile();
  while (f && count < max_count)
  {
    if (!f.isDirectory())
    {
      const char *raw = f.name();
      const char *slash = strrchr(raw, '/');
      const char *base = (slash != NULL) ? (slash + 1) : raw;
      size_t len = strlen(base);
      if (len > 5 && strcmp(base + len - 5, ".ctan") == 0)
      {
        snprintf(out_list[count].name, sizeof(out_list[count].name), "%s", base);
        out_list[count].size_bytes = (uint32_t)f.size();
        count++;
      }
    }
    f.close();
    f = dir.openNextFile();
  }
  dir.close();
  return count;
}

size_t fs_storage_get_ctan_size(const char *name)
{
  char path[64];
  File f;
  size_t sz;

  if (!g_fs_ready || !build_ctan_path(name, path, sizeof(path)))
    return 0;

  f = FFat.open(path, FILE_READ);
  if (!f)
    return 0;

  sz = f.size();
  f.close();
  return sz;
}

bool fs_storage_read_ctan(const char *name, uint8_t *dst, size_t max_bytes, size_t *out_bytes)
{
  char path[64];
  File f;
  size_t sz;
  size_t got;

  if (!g_fs_ready || dst == NULL || !build_ctan_path(name, path, sizeof(path)))
    return false;

  f = FFat.open(path, FILE_READ);
  if (!f)
    return false;

  sz = f.size();
  if (sz == 0 || sz > max_bytes)
  {
    f.close();
    return false;
  }

  got = f.read(dst, sz);
  f.close();
  if (out_bytes != NULL)
    *out_bytes = got;
  return (got == sz);
}

bool fs_storage_delete_ctan(const char *name)
{
  char path[64];

  if (!g_fs_ready || ota_manager_is_active() || !build_ctan_path(name, path, sizeof(path)))
    return false;

  if (!FFat.exists(path))
    return false;

  return FFat.remove(path);
}

bool fs_storage_write_begin(const char *name)
{
  if (!g_fs_ready || ota_manager_is_active())
    return false;

  if (g_upload_file)
    g_upload_file.close();

  if (!build_ctan_path(name, g_upload_path, sizeof(g_upload_path)))
    return false;

  g_upload_file = FFat.open(g_upload_path, FILE_WRITE);
  return (bool)g_upload_file;
}

bool fs_storage_write_chunk(const uint8_t *data, size_t len)
{
  if (!g_upload_file || data == NULL || ota_manager_is_active())
    return false;
  if (len == 0)
    return true;

  return g_upload_file.write(data, len) == len;
}

void fs_storage_write_end(bool keep_file)
{
  if (g_upload_file)
    g_upload_file.close();

  if (!keep_file && g_upload_path[0] != '\0')
    FFat.remove(g_upload_path);

  g_upload_path[0] = '\0';
}
