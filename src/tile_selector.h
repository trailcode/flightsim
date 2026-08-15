#pragma once

#include "globe_camera.h"
#include "web_mercator.h"

#include <glm/glm.hpp>

#include <vector>

namespace globe
{
struct Tile_selector_stats
{
  int selected_level_min = 0;
  int selected_level_max = 0;
  int tile_count         = 0;
  int tiles_visited      = 0;
  int culled_horizon     = 0;
  int culled_frustum     = 0;
  int refined            = 0;
};

struct Tile_select_params
{
  const camera::Globe_camera* cam        = nullptr;
  glm::dmat4                  view_proj{1.0};
  int                         viewport_w = 0;
  int                         viewport_h = 0;
  int                         min_z      = 0;
  int                         max_z      = 18;
  // Refine while imagery SSE (screen px per texel) > maximum_sse / lod_multiplier.
  // maximum_sse=1 -> aim for ~1 screen pixel per texture texel at lod_multiplier=1.
  double                      maximum_sse    = 1.0;
  double                      lod_multiplier = 1.0;
  int                         max_tiles      = 512;
};

// BFS quadtree: cull (horizon then frustum), refine by imagery SSE; keep parents when the budget is full.
std::vector<geo::Tile_id> select_tiles(const Tile_select_params& params, Tile_selector_stats* stats);
} // namespace globe
