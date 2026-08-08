#pragma once

#include "camera/globe_camera.h"
#include "geo/web_mercator.h"

#include <vector>

namespace globe
{
struct Tile_selector_stats
{
  int selected_level = 0;
  int tile_count     = 0;
};

// Pick Web Mercator tiles covering the camera look-at neighborhood at an altitude-based LOD.
std::vector<geo::Tile_id> select_tiles(const camera::Globe_camera& cam, int min_z, int max_z, Tile_selector_stats* stats);
} // namespace globe
