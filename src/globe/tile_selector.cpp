#include "globe/tile_selector.h"

#include "geo/constants.h"
#include "globe/tile_obb.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace globe
{
namespace
{
// Cesium TerrainProvider.heightmapTerrainQuality
constexpr double c_heightmap_terrain_quality = 0.25;

// Cesium: (ellipsoid.maximumRadius * 2 * PI * quality) / (tileImageWidth * numberOfTilesAtLevelZero)
double level_zero_geometric_error_()
{
  constexpr int c_tiles_x_at_zero = 1; // Web Mercator
  return (geo::c_earth_radius * 2.0 * geo::c_pi * c_heightmap_terrain_quality) /
         (static_cast<double>(geo::c_web_mercator_tile_size_px) * static_cast<double>(c_tiles_x_at_zero));
}

double geometric_error_at_level_(int level)
{
  return level_zero_geometric_error_() / static_cast<double>(1 << level);
}

// Cesium PerspectiveFrustum.sseDenominator = 2 * tan(0.5 * fovy)
double sse_denominator_(double fovy_rad)
{
  return 2.0 * std::tan(0.5 * std::max(1e-4, fovy_rad));
}

double distance_to_obb_(const glm::dvec3& eye, const Tile_obb& obb)
{
  const glm::dvec3 d(glm::dot(eye - obb.center, obb.axis[0]), glm::dot(eye - obb.center, obb.axis[1]),
                     glm::dot(eye - obb.center, obb.axis[2]));

  const glm::dvec3 q(std::clamp(d.x, -obb.half.x, obb.half.x), std::clamp(d.y, -obb.half.y, obb.half.y),
                     std::clamp(d.z, -obb.half.z, obb.half.z));
  return glm::length(d - q);
}

// Cesium QuadtreePrimitive.screenSpaceError (3D perspective).
double screen_space_error_(int level, double distance_m, double fovy_rad, int viewport_h)
{
  const double dist = std::max(1.0, distance_m);
  const double err  = geometric_error_at_level_(level);
  return (err * static_cast<double>(viewport_h)) / (dist * sse_denominator_(fovy_rad));
}

struct Visit_ctx
{
  const Tile_select_params* params = nullptr;
  glm::dvec3                eye{0.0};
  double                    maximum_sse = 2.0;
  int                       max_z       = 15;
  int                       max_tiles   = 512;

  std::vector<geo::Tile_id>* selected = nullptr;
  Tile_selector_stats*       stats    = nullptr;
};

void visit_tile_(const geo::Tile_id& id, Visit_ctx& ctx)
{
  if (static_cast<int>(ctx.selected->size()) >= ctx.max_tiles)
    return;

  if (ctx.stats)
    ++ctx.stats->tiles_visited;

  // Hemisphere/horizon cull first (cheap, rectangle vs visible cap), then frustum.
  if (!tile_horizon_visible(id, ctx.eye))
  {
    if (ctx.stats)
      ++ctx.stats->culled_horizon;
    return;
  }

  const Tile_obb obb = make_tile_obb(id);
  if (!tile_obb_frustum_visible(obb, ctx.params->view_proj))
  {
    if (ctx.stats)
      ++ctx.stats->culled_frustum;
    return;
  }

  const double distance = distance_to_obb_(ctx.eye, obb);
  const double sse =
      screen_space_error_(id.z, distance, ctx.params->cam->fovy_rad(), ctx.params->viewport_h);

  // Meets SSE (or at max level) -> select. Else refine children (Cesium visitTile).
  const bool meets_sse = sse < ctx.maximum_sse;
  if (meets_sse || id.z >= ctx.max_z)
  {
    ctx.selected->push_back(id);
    return;
  }

  if (ctx.stats)
    ++ctx.stats->refined;

  const geo::Tile_id children[4] = {
      {id.z + 1, id.y * 2, id.x * 2},
      {id.z + 1, id.y * 2, id.x * 2 + 1},
      {id.z + 1, id.y * 2 + 1, id.x * 2},
      {id.z + 1, id.y * 2 + 1, id.x * 2 + 1},
  };

  // Near-to-far child order helps loading priority; selection still visits all.
  int order[4] = {0, 1, 2, 3};
  double child_dist[4];
  for (int i = 0; i < 4; ++i)
    child_dist[i] = distance_to_obb_(ctx.eye, make_tile_obb(children[i]));
  std::sort(order, order + 4, [&](int a, int b) { return child_dist[a] < child_dist[b]; });

  const std::size_t before = ctx.selected->size();
  for (int i = 0; i < 4; ++i)
    visit_tile_(children[order[i]], ctx);

  // If every child was culled, keep the parent (avoid holes).
  if (ctx.selected->size() == before)
    ctx.selected->push_back(id);
}
} // namespace

std::vector<geo::Tile_id> select_tiles(const Tile_select_params& params, Tile_selector_stats* stats)
{
  std::vector<geo::Tile_id> selected;
  if (!params.cam || params.viewport_w < 1 || params.viewport_h < 1)
    return selected;

  const int min_z = std::max(0, params.min_z);
  const int max_z = std::min(18, std::max(min_z, params.max_z));

  Tile_selector_stats local{};

  Visit_ctx ctx{};
  ctx.params       = &params;
  ctx.eye          = params.cam->eye_ecef();
  ctx.maximum_sse  = std::max(0.5, params.maximum_sse);
  ctx.max_z        = max_z;
  ctx.max_tiles    = std::max(1, params.max_tiles);
  ctx.selected     = &selected;
  ctx.stats        = &local;

  // Cesium: QuadtreeTile.createLevelZeroTiles -- Web Mercator has 1x1 at level 0.
  // If min_z > 0, start with the full set at min_z (rare); default min_z is 0.
  if (min_z == 0)
  {
    visit_tile_(geo::Tile_id{0, 0, 0}, ctx);
  }
  else
  {
    const int n = geo::tile_count_at_level(min_z);
    for (int y = 0; y < n; ++y)
      for (int x = 0; x < n; ++x)
        visit_tile_(geo::Tile_id{min_z, y, x}, ctx);
  }

  int z_min = 99, z_max = -1;
  for (const geo::Tile_id& id : selected)
  {
    z_min = std::min(z_min, id.z);
    z_max = std::max(z_max, id.z);
  }

  local.tile_count         = static_cast<int>(selected.size());
  local.selected_level_min = (z_max >= 0) ? z_min : 0;
  local.selected_level_max = (z_max >= 0) ? z_max : 0;

  if (stats)
    *stats = local;
  return selected;
}
} // namespace globe
