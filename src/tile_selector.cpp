#include "tile_selector.h"

#include "constants.h"
#include "tile_obb.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <unordered_set>
#include <vector>

namespace globe
{
namespace
{
// Cesium PerspectiveFrustum.sseDenominator = 2 * tan(0.5 * fovy)
double sse_denominator_(double fovy_rad) { return 2.0 * std::tan(0.5 * std::max(1e-4, fovy_rad)); }

double distance_to_obb_(const glm::dvec3& eye, const Tile_obb& obb)
{
  const glm::dvec3 d(glm::dot(eye - obb.center, obb.axis[0]), glm::dot(eye - obb.center, obb.axis[1]),
                     glm::dot(eye - obb.center, obb.axis[2]));

  const glm::dvec3 q(std::clamp(d.x, -obb.half.x, obb.half.x), std::clamp(d.y, -obb.half.y, obb.half.y),
                     std::clamp(d.z, -obb.half.z, obb.half.z));
  return glm::length(d - q);
}

bool unmeshed_terrain3d_fallback_(const Tile_obb& obb)
{
  return obb.height_min_m <= geo::c_terrain_height_min_m + 0.5 && obb.height_max_m >= geo::c_terrain_height_max_m - 0.5;
}

// Plan-view origin for imagery SSE: sea-level when the box is the Terrain3D fallback slab
// (camera is often inside that slab; using its center under-refines). Mesh / ancestor range
// keeps the OBB center (mean terrain height).
glm::dvec3 sse_origin_(const Tile_obb& obb)
{
  if (unmeshed_terrain3d_fallback_(obb))
  {
    const double mean_h = 0.5 * (obb.height_min_m + obb.height_max_m);
    return obb.center - obb.axis[2] * mean_h;
  }
  else
    return obb.center;
}

// Distance to the horizontal tile rectangle in the SSE origin plane. Not ellipsoid
// altitude (that is ~1.8 km at Denver while AGL is ~200 m) and not 3D distance to a
// tall height-padded box (0 when the eye is inside).
double imagery_view_distance_(const Tile_obb& obb, const glm::dvec3& eye)
{
  const glm::dvec3 origin = sse_origin_(obb);
  const glm::dvec3 d(glm::dot(eye - origin, obb.axis[0]), glm::dot(eye - origin, obb.axis[1]),
                     glm::dot(eye - origin, obb.axis[2]));
  const double     qx = std::clamp(d.x, -obb.half.x, obb.half.x);
  const double     qy = std::clamp(d.y, -obb.half.y, obb.half.y);
  return std::max(1.0, glm::length(glm::dvec3(d.x - qx, d.y - qy, d.z)));
}

// Imagery SSE: screen pixels covered by one texture texel. 1.0 means 1:1 pixel match.
// Geometric meters-per-texel is the authority. Projected horizontal extent may raise SSE
// when all four corners are in front with sane NDC. Wild NDC (camera inside the tile) is
// ignored so LOD cannot jump to max_z.
double imagery_sse_(const Tile_obb& obb, const Tile_select_params& params, const glm::dvec3& eye)
{
  const double tile_px = static_cast<double>(geo::c_web_mercator_tile_size_px);

  const double edge_m           = 2.0 * std::max(obb.half.x, obb.half.y);
  const double meters_per_texel = std::max(1e-6, edge_m / tile_px);
  const double dist             = imagery_view_distance_(obb, eye);
  const double geometric =
      (meters_per_texel * static_cast<double>(params.viewport_h)) / (dist * sse_denominator_(params.cam->fovy_rad()));

  double           min_x = 0.0, min_y = 0.0, max_x = 0.0, max_y = 0.0;
  int              n_proj   = 0;
  bool             ndc_sane = true;
  const glm::dvec3 origin   = sse_origin_(obb);
  // Project the horizontal tile rectangle at the SSE origin. OBB up-extent / raised center
  // must not drive imagery SSE / LOD.
  for (int iy = 0; iy < 2; ++iy)
  {
    for (int ix = 0; ix < 2; ++ix)
    {
      const double     sx   = (ix == 0) ? -obb.half.x : obb.half.x;
      const double     sy   = (iy == 0) ? -obb.half.y : obb.half.y;
      const glm::dvec3 p    = origin + obb.axis[0] * sx + obb.axis[1] * sy;
      const glm::dvec4 clip = params.view_proj * glm::dvec4(p, 1.0);
      if (clip.w <= 1e-9)
        continue;

      const double inv_w = 1.0 / clip.w;
      const double ndc_x = clip.x * inv_w;
      const double ndc_y = clip.y * inv_w;
      if (std::abs(ndc_x) > 4.0 || std::abs(ndc_y) > 4.0)
        ndc_sane = false;

      const double sx_px = (ndc_x * 0.5 + 0.5) * static_cast<double>(params.viewport_w);
      const double sy_px = (1.0 - (ndc_y * 0.5 + 0.5)) * static_cast<double>(params.viewport_h);
      if (n_proj == 0)
      {
        min_x = max_x = sx_px;
        min_y = max_y = sy_px;
      }
      else
      {
        min_x = std::min(min_x, sx_px);
        min_y = std::min(min_y, sy_px);
        max_x = std::max(max_x, sx_px);
        max_y = std::max(max_y, sy_px);
      }
      ++n_proj;
    }
  }

  if (n_proj == 4 && ndc_sane)
  {
    const double screen_ext = std::max(max_x - min_x, max_y - min_y);
    const double projected  = screen_ext / tile_px;
    if (projected > 1.0)
      return std::max(geometric, projected);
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

  std::vector<geo::Tile_id>* selected    = nullptr;
  std::deque<geo::Tile_id>*  work        = nullptr;
  std::vector<geo::Tile_id>* refined_ids = nullptr;
  Tile_selector_stats*       stats       = nullptr;
};

void mark_covered_(std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& covered, geo::Tile_id id)
{
  while (true)
  {
    covered.insert(id);
    if (id.z == 0)
      break;
    else
      id = geo::parent_tile(id);
  }
}

void children4_(const geo::Tile_id& id, geo::Tile_id out[4])
{
  out[0] = {id.z + 1, id.y * 2, id.x * 2};
  out[1] = {id.z + 1, id.y * 2, id.x * 2 + 1};
  out[2] = {id.z + 1, id.y * 2 + 1, id.x * 2};
  out[3] = {id.z + 1, id.y * 2 + 1, id.x * 2 + 1};
}

void consider_tile_(const geo::Tile_id& id, Visit_ctx& ctx)
{
  if (ctx.stats)
    ++ctx.stats->tiles_visited;

  // Hemisphere/horizon cull first, then frustum (OBB vs side planes).
  if (!tile_horizon_visible(id, ctx.eye))
  {
    if (ctx.stats)
      ++ctx.stats->culled_horizon;
    return;
  }

  const Tile_obb     obb        = make_tile_obb(id);
  const geo::Tile_id under_look =
      geo::lon_lat_to_tile(ctx.params->cam->look_at_lon(), ctx.params->cam->look_at_lat(), id.z);
  // Screen-center / look-at tile stays even when the ENU OBB misses the frustum (tilted close-up).
  if (under_look != id && !tile_frustum_visible(id, obb, ctx.params->view_proj, ctx.eye))
  {
    if (ctx.stats)
      ++ctx.stats->culled_frustum;
    return;
  }

  const double sse       = imagery_sse_(obb, *ctx.params, ctx.eye);
  const bool   meets_sse = sse <= ctx.maximum_sse;
  if (meets_sse || id.z >= ctx.max_z)
  {
    ctx.selected->push_back(id);
    return;
  }

  // Split replaces this tile with 4 children. After pop, selected + work + 4 must fit.
  if (static_cast<int>(ctx.selected->size()) + static_cast<int>(ctx.work->size()) + 4 > ctx.max_tiles)
  {
    ctx.selected->push_back(id);
    return;
  }

  if (ctx.stats)
    ++ctx.stats->refined;

  if (ctx.refined_ids)
    ctx.refined_ids->push_back(id);

  geo::Tile_id children[4];
  children4_(id, children);

  int    order[4] = {0, 1, 2, 3};
  double child_dist[4];
  for (int i = 0; i < 4; ++i)
    child_dist[i] = distance_to_obb_(ctx.eye, make_tile_obb(children[i]));
  std::sort(order, order + 4, [&](int a, int b) { return child_dist[a] < child_dist[b]; });

  for (int i = 0; i < 4; ++i)
    ctx.work->push_back(children[order[i]]);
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

  std::deque<geo::Tile_id>  work;
  std::vector<geo::Tile_id> refined;

  Visit_ctx ctx{};
  ctx.params      = &params;
  ctx.eye         = params.cam->eye_ecef();
  ctx.maximum_sse = max_sse;
  ctx.max_z       = max_z;
  ctx.max_tiles   = std::max(1, params.max_tiles);
  ctx.selected    = &selected;
  ctx.work        = &work;
  ctx.refined_ids = &refined;
  ctx.stats       = &local;

  // Web Mercator has 1x1 at level 0. If min_z > 0, start with the full set at min_z.
  if (min_z != 0)
  {
    const int n = geo::tile_count_at_level(min_z);
    for (int y = 0; y < n; ++y)
      for (int x = 0; x < n; ++x)
        work.push_back(geo::Tile_id{min_z, y, x});
  }
  else
    work.push_back(geo::Tile_id{0, 0, 0});

  while (!work.empty())
  {
    const geo::Tile_id id = work.front();
    work.pop_front();
    consider_tile_(id, ctx);
  }

  // A parent can pass frustum and then split while some or all children fail. Keep the parent
  // when nothing landed, and force-select horizon-visible children that the frustum dropped so
  // the quadtree has no on-screen holes (partial child cull used to pop tiles in and out).
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> covered;
  covered.reserve(selected.size() * 8u + refined.size() * 4u);
  for (const geo::Tile_id& s : selected)
    mark_covered_(covered, s);

  const glm::dvec3 eye = params.cam->eye_ecef();
  std::sort(refined.begin(), refined.end(),
            [](const geo::Tile_id& a, const geo::Tile_id& b) { return a.z > b.z; });
  for (const geo::Tile_id& p : refined)
  {
    if (covered.find(p) == covered.end())
    {
      selected.push_back(p);
      mark_covered_(covered, p);
    }
    else
    {
      geo::Tile_id ch[4];
      children4_(p, ch);
      for (int i = 0; i < 4; ++i)
      {
        if (covered.find(ch[i]) == covered.end() && tile_horizon_visible(ch[i], eye))
        {
          selected.push_back(ch[i]);
          mark_covered_(covered, ch[i]);
        }
        else
          continue;
      }
    }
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
