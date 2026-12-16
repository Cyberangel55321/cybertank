#ifndef SCENE_FISH_TANK_H
#define SCENE_FISH_TANK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FISH_SPECIES_COUNT    10
#define FISH_MAX_PER_SPECIES  4
#define FISH_MAX_TOTAL        14

typedef enum
{
  FISH_ID_CLOWNFISH = 0,
  FISH_ID_GOLDFISH  = 1,
  FISH_ID_BETTA     = 2,
  FISH_ID_BLUE_TANG = 3,
  FISH_ID_TURTLE    = 4,
  FISH_ID_JELLYFISH = 5,
  FISH_ID_SEAHORSE  = 6,
  FISH_ID_LOBSTER   = 7,
  FISH_ID_CRAB      = 8,
  FISH_ID_CLAM      = 9
} FishSpeciesId;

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

void scene_fish_tank_set_species_count(uint8_t species_id, uint8_t count);
uint8_t scene_fish_tank_get_species_count(uint8_t species_id);
void scene_fish_tank_set_all_counts(const uint8_t counts[FISH_SPECIES_COUNT]);
void scene_fish_tank_clear_all(void);
void scene_fish_tank_reset_default_counts(void);
uint8_t scene_fish_tank_get_total_count(void);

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
