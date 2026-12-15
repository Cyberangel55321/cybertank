#include "core/storage.h"

#include <Preferences.h>

#define NVS_NAMESPACE   "cybertank"
#define KEY_SCENE       "scene"
#define KEY_MIRROR      "mirror"
#define KEY_BRIGHTNESS  "bright"

static Preferences g_prefs;
static bool g_ready = false;

bool storage_init(void)
{
  g_ready = g_prefs.begin(NVS_NAMESPACE, false);
  return g_ready;
}

void storage_load_state(AppState *state)
{
  if (!g_ready || state == NULL)
    return;

  state->scene_index = g_prefs.getUChar(KEY_SCENE, state->scene_index);
  state->mirror_enabled = g_prefs.getBool(KEY_MIRROR, state->mirror_enabled);
  state->brightness = g_prefs.getUChar(KEY_BRIGHTNESS, state->brightness);
}

void storage_save_state(const AppState *state)
{
  if (!g_ready || state == NULL)
    return;

  g_prefs.putUChar(KEY_SCENE, state->scene_index);
  g_prefs.putBool(KEY_MIRROR, state->mirror_enabled);
  g_prefs.putUChar(KEY_BRIGHTNESS, state->brightness);
}

void storage_reset_all(void)
{
  if (!g_ready)
    return;

  g_prefs.clear();
}
