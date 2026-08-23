#include "tile_obb.h"

#include "mesh_terrain.h"
#include "constants.h"
#include "ecef.h"
#include "tile_cache.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace globe
{
namespace
{
struct Cached_obb
{
  Tile_obb obb;
  bool     from_mesh = false;
  double   h_min     = 0.0;
  double   h_max     = 0.0;
};

bool                                                s_unmeshed_height_pad = false;
tiles::Tile_cache*                                  s_elev_cache          = nullptr;
std::unordered_set<geo::Tile_id, geo::Tile_id_hash> s_obb_elev_used;

std::unordered_map<geo::Tile_id, Cached_obb, geo::Tile_id_hash>& obb_cache_()
{
  static std::unordered_map<geo::Tile_id, Cached_obb, geo::Tile_id_hash> cache;
  return cache;
}

void evict_sea_level_obbs_if_full_(std::unordered_map<geo::Tile_id, Cached_obb, geo::Tile_id_hash>& cache)
{
  if (cache.size() < 16384u)
    return;

  for (auto it = cache.begin(); it != cache.end();)
  {
    if (!it->second.from_mesh)
      it = cache.erase(it);
    else
      ++it;
  }

  if (cache.size() >= 16384u)
    cache.clear();
}

void sample_surface_(double lat, double lon, glm::dvec3& out) { out = geo::geodetic_to_ecef(geo::Geodetic{lat, lon, 0.0}); }

void init_obb_axes_(const geo::Tile_id& id, Tile_obb& obb)
{
  double clon = 0.0, clat = 0.0;
  geo::tile_uv_to_lon_lat(id, 0.5, 0.5, clon, clat);
  obb.center = geo::geodetic_to_ecef(geo::Geodetic{clat, clon, 0.0});

  const glm::dmat3 enu = geo::enu_basis(clat, clon);
  obb.axis[0]          = enu[0];
  obb.axis[1]          = enu[1];
  obb.axis[2]          = enu[2];
}

void finish_obb_(Tile_obb& obb, glm::dvec3 local_min, glm::dvec3 local_max)
{
  local_min -= glm::dvec3(1.0);
  local_max += glm::dvec3(1.0);

  const glm::dvec3 local_center = 0.5 * (local_min + local_max);
  obb.half                      = 0.5 * (local_max - local_min);
  obb.center = obb.center + obb.axis[0] * local_center.x + obb.axis[1] * local_center.y + obb.axis[2] * local_center.z;

  int ci = 0;
  for (int iz = 0; iz < 2; ++iz)
    for (int iy = 0; iy < 2; ++iy)
      for (int ix = 0; ix < 2; ++ix)
      {
        const double sx   = (ix == 0) ? -obb.half.x : obb.half.x;
        const double sy   = (iy == 0) ? -obb.half.y : obb.half.y;
        const double sz   = (iz == 0) ? -obb.half.z : obb.half.z;
        obb.corners[ci++] = obb.center + obb.axis[0] * sx + obb.axis[1] * sy + obb.axis[2] * sz;
      }
}

void accumulate_local_(const Tile_obb& obb, const glm::dvec3& p, glm::dvec3& local_min, glm::dvec3& local_max)
{
  const glm::dvec3 d = p - obb.center;
  const glm::dvec3 l(glm::dot(d, obb.axis[0]), glm::dot(d, obb.axis[1]), glm::dot(d, obb.axis[2]));
  local_min = glm::min(local_min, l);
  local_max = glm::max(local_max, l);
}

void unmeshed_height_range_(const geo::Tile_id& id, double& h_min, double& h_max)
{
  h_min = 0.0;
  h_max = 0.0;
  if (!s_unmeshed_height_pad)
    return;

  if (s_elev_cache)
  {
    geo::Tile_id source{};
    if (s_elev_cache->peek_elevation_height_range(id, h_min, h_max, source))
    {
      s_obb_elev_used.insert(source);
      return;
    }
  }

  h_min = geo::c_terrain_height_min_m;
  h_max = geo::c_terrain_height_max_m;
}

Tile_obb make_unmeshed_obb_(const geo::Tile_id& id, double h_min, double h_max)
{
  Tile_obb obb;
  init_obb_axes_(id, obb);

  glm::dvec3   samples[9];
  const double uvs[9][2] = {{0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}, {1.0, 1.0}, {0.5, 0.0},
                            {0.5, 1.0}, {0.0, 0.5}, {1.0, 0.5}, {0.5, 0.5}};
  glm::dvec3   local_min(1e300);
  glm::dvec3   local_max(-1e300);
  for (int i = 0; i < 9; ++i)
  {
    double lon = 0.0, lat = 0.0;
    geo::tile_uv_to_lon_lat(id, uvs[i][0], uvs[i][1], lon, lat);
    sample_surface_(lat, lon, samples[i]);
    accumulate_local_(obb, samples[i], local_min, local_max);
  }

  // ENU-Z only so half.x / half.y (imagery SSE) stay the sea-level footprint.
  local_min.z += h_min;
  local_max.z += h_max;
  obb.height_min_m = h_min;
  obb.height_max_m = h_max;
  finish_obb_(obb, local_min, local_max);
  return obb;
}

Tile_obb make_mesh_obb_(const geo::Tile_id& id, const tiles::Mesh_terrain& mesh)
{
  Tile_obb obb;
  init_obb_axes_(id, obb);

  const glm::dvec3 origin(mesh.origin_x, mesh.origin_y, mesh.origin_z);
  glm::dvec3       local_min(1e300);
  glm::dvec3       local_max(-1e300);
  for (const tiles::Mesh_terrain_vertex& vtx : mesh.vertices)
  {
    const glm::dvec3 p(origin.x + static_cast<double>(vtx.px), origin.y + static_cast<double>(vtx.py),
                       origin.z + static_cast<double>(vtx.pz));
    accumulate_local_(obb, p, local_min, local_max);
  }

  obb.height_min_m = local_min.z;
  obb.height_max_m = local_max.z;
  finish_obb_(obb, local_min, local_max);
  return obb;
}
} // namespace

void set_unmeshed_obb_height_pad(bool enabled, tiles::Tile_cache* cache)
{
  s_unmeshed_height_pad = enabled;
  if (!enabled)
    s_elev_cache = nullptr;
  else
    s_elev_cache = cache;
}

void begin_unmeshed_obb_height_frame() { s_obb_elev_used.clear(); }

std::vector<geo::Tile_id> take_unmeshed_obb_elevation_ids()
{
  std::vector<geo::Tile_id> ids(s_obb_elev_used.begin(), s_obb_elev_used.end());
  s_obb_elev_used.clear();
  return ids;
}

Tile_obb make_tile_obb(const geo::Tile_id& id)
{
  auto& cache = obb_cache_();
  auto  it    = cache.find(id);
  if (it != cache.end() && it->second.from_mesh)
    return it->second.obb;

  double h_min = 0.0;
  double h_max = 0.0;
  unmeshed_height_range_(id, h_min, h_max);

  if (it != cache.end() && !it->second.from_mesh && it->second.h_min == h_min && it->second.h_max == h_max)
    return it->second.obb;

  evict_sea_level_obbs_if_full_(cache);
  Tile_obb obb = make_unmeshed_obb_(id, h_min, h_max);
  cache[id]    = Cached_obb{obb, false, h_min, h_max};
  return obb;
}

void set_tile_obb_from_mesh(const geo::Tile_id& id, const tiles::Mesh_terrain& mesh)
{
  if (mesh.vertices.empty())
    return;

  auto& cache = obb_cache_();
  auto  it    = cache.find(id);
  if (it == cache.end())
    evict_sea_level_obbs_if_full_(cache);

  cache[id] = Cached_obb{make_mesh_obb_(id, mesh), true, 0.0, 0.0};
}

glm::dvec3 tile_obb_closest_point(const Tile_obb& obb, const glm::dvec3& p)
{
  const glm::dvec3 d(glm::dot(p - obb.center, obb.axis[0]), glm::dot(p - obb.center, obb.axis[1]),
                     glm::dot(p - obb.center, obb.axis[2]));
  const glm::dvec3 q(std::clamp(d.x, -obb.half.x, obb.half.x), std::clamp(d.y, -obb.half.y, obb.half.y),
                     std::clamp(d.z, -obb.half.z, obb.half.z));
  return obb.center + obb.axis[0] * q.x + obb.axis[1] * q.y + obb.axis[2] * q.z;
}

void tile_obb_view_depth_range(const Tile_obb& obb, const glm::dvec3& eye, const glm::dvec3& forward, double& out_min_z,
                               double& out_max_z)
{
  const double cz = glm::dot(obb.center - eye, forward);
  const double rz = std::abs(glm::dot(obb.axis[0], forward)) * obb.half.x +
                    std::abs(glm::dot(obb.axis[1], forward)) * obb.half.y +
                    std::abs(glm::dot(obb.axis[2], forward)) * obb.half.z;
  out_min_z = cz - rz;
  out_max_z = cz + rz;
}

bool tile_horizon_visible(const geo::Tile_id& id, const glm::dvec3& eye_ecef)
{
  // Visible surface = spherical cap around the eye nadir with angular radius acos(R/d).
  // A sea-level tile is visible iff its lon/lat rectangle intersects that cap. This works
  // at every tile size, unlike sampling OBB corner directions (which culls coarse tiles
  // whose corners point away from the eye even though the tile fills the screen).
  const double d = glm::length(eye_ecef);
  if (d <= geo::c_earth_radius * 1.000001)
    return true; // at/under the surface: never horizon-cull

  const double cap = std::acos(std::clamp(geo::c_earth_radius / d, -1.0, 1.0));

  const geo::Geodetic       nadir = geo::ecef_to_geodetic(eye_ecef);
  const geo::Lon_lat_bounds b     = geo::tile_lon_lat_bounds(id);

  // Closest rectangle point to the nadir (lon handled relative to the tile center for wrap safety).
  const double lat_c  = std::clamp(nadir.lat_rad, b.south_lat_rad, b.north_lat_rad);
  const double mid    = 0.5 * (b.west_lon_rad + b.east_lon_rad);
  const double half_w = 0.5 * (b.east_lon_rad - b.west_lon_rad);
  const double rel    = std::clamp(geo::wrap_lon_rad(nadir.lon_rad - mid), -half_w, half_w);
  const double lon_c  = mid + rel;

  const glm::dvec3 n_nadir = geo::geodetic_normal(nadir.lat_rad, nadir.lon_rad);
  const glm::dvec3 n_tile  = geo::geodetic_normal(lat_c, lon_c);
  const double     angle   = std::acos(std::clamp(glm::dot(n_nadir, n_tile), -1.0, 1.0));

  constexpr double c_pad = 0.05; // ~3 deg slack (lat/lon clamp is approximate, imagery has parallax)
  return angle <= cap + c_pad;
}

bool project_tile_obb_screen(const Tile_obb& obb, const glm::dmat4& view_proj, int viewport_w, int viewport_h,
                             double& out_min_x, double& out_min_y, double& out_max_x, double& out_max_y)
{
  if (viewport_w < 1 || viewport_h < 1)
    return false;

  bool   any   = false;
  double min_x = 0.0, min_y = 0.0, max_x = 0.0, max_y = 0.0;

  for (const glm::dvec3& c : obb.corners)
  {
    const glm::dvec4 clip = view_proj * glm::dvec4(c, 1.0);
    if (clip.w <= 1e-9)
      continue;

    const double inv_w = 1.0 / clip.w;
    const double ndc_x = clip.x * inv_w;
    const double ndc_y = clip.y * inv_w;
    const double sx    = (ndc_x * 0.5 + 0.5) * static_cast<double>(viewport_w);
    const double sy    = (1.0 - (ndc_y * 0.5 + 0.5)) * static_cast<double>(viewport_h);

    if (!any)
    {
      min_x = max_x = sx;
      min_y = max_y = sy;
      any           = true;
    }
    else
    {
      min_x = std::min(min_x, sx);
      min_y = std::min(min_y, sy);
      max_x = std::max(max_x, sx);
      max_y = std::max(max_y, sy);
    }
  }

  if (!any)
    return false;

  out_min_x = min_x;
  out_min_y = min_y;
  out_max_x = max_x;
  out_max_y = max_y;
  return true;
}

double tile_obb_sse_pixels(const Tile_obb& obb, const glm::dmat4& view_proj, int viewport_w, int viewport_h)
{
  double min_x, min_y, max_x, max_y;
  if (!project_tile_obb_screen(obb, view_proj, viewport_w, viewport_h, min_x, min_y, max_x, max_y))
    return 0.0;

  const double w = max_x - min_x;
  const double h = max_y - min_y;
  return std::max(w, h);
}

bool tile_frustum_visible(const geo::Tile_id& id, const Tile_obb& obb, const glm::dmat4& view_proj, const glm::dvec3& eye_ecef)
{
  // ENU OBBs and a handful of surface samples cannot represent a Web Mercator cell that
  // spans tens of degrees (z0 is the whole map, centered at lat 0 / lon 0). Horizon already
  // limited us to the visible cap; skip OBB frustum so the root can split.
  const geo::Lon_lat_bounds bounds = geo::tile_lon_lat_bounds(id);
  const double              span =
      std::max(bounds.east_lon_rad - bounds.west_lon_rad, bounds.north_lat_rad - bounds.south_lat_rad);
  constexpr double c_obb_max_span_rad = 20.0 * geo::c_deg_to_rad;
  if (span > c_obb_max_span_rad)
    return true;

  // Tile under the eye: the camera sits in / above this cell, so a distant ENU box (or a
  // mesh-fitted one that no longer pokes the frustum) must not drop the underfoot branch.
  const geo::Geodetic nadir = geo::ecef_to_geodetic(eye_ecef);
  if (geo::lon_lat_to_tile(nadir.lon_rad, nadir.lat_rad, id.z) == id)
    return true;

  // Broadphase: OBB vs frustum side planes (Gribb-Hartmann).
  // glm is column-major: row i is (m[0][i], m[1][i], m[2][i], m[3][i]).
  const glm::dvec4 row0(view_proj[0][0], view_proj[1][0], view_proj[2][0], view_proj[3][0]);
  const glm::dvec4 row1(view_proj[0][1], view_proj[1][1], view_proj[2][1], view_proj[3][1]);
  const glm::dvec4 row3(view_proj[0][3], view_proj[1][3], view_proj[2][3], view_proj[3][3]);

  const glm::dvec4 planes[4] = {row3 + row0, row3 - row0, row3 + row1, row3 - row1};

  for (const glm::dvec4& plane : planes)
  {
    const glm::dvec3 n(plane.x, plane.y, plane.z);
    const double     r = obb.half.x * std::abs(glm::dot(n, obb.axis[0])) + obb.half.y * std::abs(glm::dot(n, obb.axis[1])) +
                     obb.half.z * std::abs(glm::dot(n, obb.axis[2]));
    const double dist = glm::dot(n, obb.center) + plane.w;
    if (dist < -r)
      return false;
  }

  const double alt_m = std::max(1.0, glm::length(eye_ecef) - geo::c_earth_radius);

  const glm::dvec3 d(glm::dot(eye_ecef - obb.center, obb.axis[0]), glm::dot(eye_ecef - obb.center, obb.axis[1]),
                     glm::dot(eye_ecef - obb.center, obb.axis[2]));
  const double     qx         = std::clamp(d.x, -obb.half.x, obb.half.x);
  const double     qy         = std::clamp(d.y, -obb.half.y, obb.half.y);
  const double     horiz_dist = std::hypot(d.x - qx, d.y - qy);
  const double     horiz_r    = std::max(obb.half.x, obb.half.y);

  // Close-up / underfoot: surface samples often straddle the near plane or sit behind the eye
  // when tilted. Use the plan-view radius so a tall height pad does not keep off-screen tiles.
  if (horiz_dist <= std::max(horiz_r * 1.5, alt_m * 2.0))
    return true;

  // Narrowphase: project surface samples at the OBB height range; require NDC AABB overlap.
  constexpr double c_uvs[5][2] = {{0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}, {1.0, 1.0}, {0.5, 0.5}};
  const double     heights[2]  = {obb.height_min_m, obb.height_max_m};
  const int        n_h         = (obb.height_min_m == obb.height_max_m) ? 1 : 2;
  bool             any_front   = false;
  double           min_x = 0.0, min_y = 0.0, max_x = 0.0, max_y = 0.0;

  for (int ih = 0; ih < n_h; ++ih)
    for (const auto& uv : c_uvs)
    {
      double lon = 0.0, lat = 0.0;
      geo::tile_uv_to_lon_lat(id, uv[0], uv[1], lon, lat);
      const glm::dvec3 p    = geo::geodetic_to_ecef(geo::Geodetic{lat, lon, heights[ih]});
      const glm::dvec4 clip = view_proj * glm::dvec4(p, 1.0);
      if (clip.w <= 1e-9)
        continue;

      const double inv_w = 1.0 / clip.w;
      const double ndc_x = clip.x * inv_w;
      const double ndc_y = clip.y * inv_w;
      if (!any_front)
      {
        min_x = max_x = ndc_x;
        min_y = max_y = ndc_y;
        any_front     = true;
      }
      else
      {
        min_x = std::min(min_x, ndc_x);
        max_x = std::max(max_x, ndc_x);
        min_y = std::min(min_y, ndc_y);
        max_y = std::max(max_y, ndc_y);
      }
    }

  if (!any_front)
    return horiz_dist <= horiz_r * 2.0;

  constexpr double c_margin = 0.15;
  return max_x >= -1.0 - c_margin && min_x <= 1.0 + c_margin && max_y >= -1.0 - c_margin && min_y <= 1.0 + c_margin;
}
} // namespace globe
