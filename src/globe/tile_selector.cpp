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

// Imagery SSE: screen pixels covered by one texture texel. 1.0 means 1:1 pixel match.
// Prefer projected OBB extent / tile size; fall back to perspective meters-per-texel.
double imagery_sse_(const Tile_obb& obb, const Tile_select_params& params, const glm::dvec3& eye)
{
  const double tile_px = static_cast<double>(geo::c_web_mercator_tile_size_px);

  const double edge_m           = 2.0 * std::max(obb.half.x, obb.half.y);
  const double meters_per_texel = std::max(1e-6, edge_m / tile_px);
  const double dist             = std::max(1.0, distance_to_obb_(eye, obb));
  const double geometric =
      (meters_per_texel * static_cast<double>(params.viewport_h)) / (dist * sse_denominator_(params.cam->fovy_rad()));

  double min_x = 0.0, min_y = 0.0, max_x = 0.0, max_y = 0.0;
  if (project_tile_obb_screen(obb, params.view_proj, params.viewport_w, params.viewport_h, min_x, min_y, max_x, max_y))
  {
    const double screen_ext = std::max(max_x - min_x, max_y - min_y);
    if (screen_ext > 1.0)
      return std::max(geometric, screen_ext / tile_px);
  }
  return geometric;
}

struct Visit_ctx
{
  const Tile_select_params* params = nullptr;
  glm::dvec3                eye{0.0};
  double                    maximum_sse = 1.0;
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

  // Hemisphere/horizon cull first, then frustum (OBB broadphase + surface NDC overlap).
  if (!tile_horizon_visible(id, ctx.eye))
  {
    if (ctx.stats)
      ++ctx.stats->culled_horizon;
    return;
  }

  const Tile_obb obb = make_tile_obb(id);
  if (!tile_frustum_visible(id, obb, ctx.params->view_proj, ctx.eye))
  {
    if (ctx.stats)
      ++ctx.stats->culled_frustum;
    return;
  }

  const double sse = imagery_sse_(obb, *ctx.params, ctx.eye);

  // Meets SSE (or at max level) -> select. Else refine children.
  const bool meets_sse = sse <= ctx.maximum_sse;
  if (meets_sse || id.z >= ctx.max_z)
  {
    ctx.selected->push_back(id);
    return;
  }

  // Budget exhausted: keep this tile instead of refining (avoids holes from a hard cap).
  if (static_cast<int>(ctx.selected->size()) >= ctx.max_tiles)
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
  int    order[4] = {0, 1, 2, 3};
  double child_dist[4];
  for (int i = 0; i < 4; ++i)
    child_dist[i] = distance_to_obb_(ctx.eye, make_tile_obb(children[i]));
  std::sort(order, order + 4, [&](int a, int b) { return child_dist[a] < child_dist[b]; });

  const std::size_t before = ctx.selected->size();
  for (int i = 0; i < 4; ++i)
    visit_tile_(children[order[i]], ctx);

  // If children produced nothing only because the tile budget filled mid-refine, keep parent.
  // Do NOT keep parent when children were horizon/frustum culled -- that reintroduced off-screen tiles.
  if (ctx.selected->size() == before && static_cast<int>(ctx.selected->size()) >= ctx.max_tiles)
    ctx.selected->push_back(id);
}
} // namespace

std::vector<geo::Tile_id> select_tiles(const Tile_select_params& params, Tile_selector_stats* stats)
{
  std::vector<geo::Tile_id> selected;
  if (!params.cam || params.viewport_w < 1 || params.viewport_h < 1)
    return selected;

  const int min_z = std::max(0, params.min_z);
  const int max_z = std::min(22, std::max(min_z, params.max_z));

  Tile_selector_stats local{};

  // maximum_sse is "screen pixels per texel" at lod_multiplier 1. Higher multiplier -> sharper.
  const double lod_mul = std::max(0.05, params.lod_multiplier);
  const double max_sse = std::max(1e-3, params.maximum_sse / lod_mul);

  Visit_ctx ctx{};
  ctx.params      = &params;
  ctx.eye         = params.cam->eye_ecef();
  ctx.maximum_sse = max_sse;
  ctx.max_z       = max_z;
  ctx.max_tiles   = std::max(1, params.max_tiles);
  ctx.selected    = &selected;
  ctx.stats       = &local;

  // Web Mercator has 1x1 at level 0. If min_z > 0, start with the full set at min_z.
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

  // Never return an empty set when the camera looks at the globe (close-up over-cull guard).
  if (selected.empty())
  {
    const double alt = std::max(1.0, params.cam->range());
    // Rough meters-per-texel target -> level (equatorial).
    const double m_per_px = (alt * sse_denominator_(params.cam->fovy_rad())) / static_cast<double>(params.viewport_h);
    int          z        = 0;
    double       res      = geo::web_mercator_resolution(0);
    while (z < max_z && res > m_per_px)
    {
      ++z;
      res *= 0.5;
    }
    z = std::clamp(z, min_z, max_z);
    selected.push_back(geo::lon_lat_to_tile(params.cam->look_at_lon(), params.cam->look_at_lat(), z));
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
