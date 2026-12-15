#ifndef SCENE_FISH_TANK_H
#define SCENE_FISH_TANK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

typedef enum
{
  FISH_SPECIES_CLOWNFISH = (1U << 0),
  FISH_SPECIES_GOLDFISH  = (1U << 1),
  FISH_SPECIES_BETTA     = (1U << 2),
  FISH_SPECIES_BLUE_TANG = (1U << 3),
  FISH_SPECIES_TURTLE    = (1U << 4),
  FISH_SPECIES_JELLYFISH = (1U << 5),
  FISH_SPECIES_SEAHORSE  = (1U << 6),
  FISH_SPECIES_LOBSTER   = (1U << 7),
  FISH_SPECIES_CRAB      = (1U << 8),
  FISH_SPECIES_CLAM      = (1U << 9),
  FISH_SPECIES_ALL       = 0x3FFU
} FishSpeciesMask;

void scene_fish_tank_set_species_mask(uint32_t mask);
uint32_t scene_fish_tank_get_species_mask(void);
void scene_fish_tank_set_bg_theme(uint8_t theme_id);
uint8_t scene_fish_tank_get_bg_theme(void);

void scene_fish_tank_enter(void);
void scene_fish_tank_update(float dt);
void scene_fish_tank_render(void);
void scene_fish_tank_feed(uint8_t amount);

#ifdef __cplusplus
}
#endif

#endif
