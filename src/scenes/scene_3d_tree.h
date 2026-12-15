#ifndef SCENE_3D_TREE_H
#define SCENE_3D_TREE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

void scene_3d_tree_enter(void);
void scene_3d_tree_update(float dt);
void scene_3d_tree_render(void);
void scene_3d_tree_feed(uint8_t amount);

#ifdef __cplusplus
}
#endif

#endif
