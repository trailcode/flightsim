#pragma once

#include "geo/constants.h"
#include "geo/ecef.h"

#include <cmath>
#include <cstdint>

namespace geo
{
struct Tile_id
{
  int z = 0;
  int y = 0;
  int x = 0;

  bool operator==(const Tile_id& o) const { return z == o.z && y == o.y && x == o.x; }
};

struct Tile_id_hash
{
  std::size_t operator()(const Tile_id& t) const noexcept
  {
    // Mix z/y/x into a size_t.
    std::size_t h = static_cast<std::size_t>(t.z);
    h            ^= static_cast<std::size_t>(t.y) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    h            ^= static_cast<std::size_t>(t.x) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
  }
};

struct Lon_lat_bounds
{
  double west_lon_rad  = 0.0;
  double south_lat_rad = 0.0;
  double east_lon_rad  = 0.0;
  double north_lat_rad = 0.0;
};

inline double web_mercator_resolution(int level)
{
  // meters per pixel at equator for 256px tiles
  return c_web_mercator_extent_m / (static_cast<double>(c_web_mercator_tile_size_px) * static_cast<double>(1 << level));
}

inline int tile_count_at_level(int level)
{
  return 1 << level;
}

inline void clamp_tile_id(Tile_id& id)
{
  if (id.z < 0)
    id.z = 0;
  if (id.z > 22)
    id.z = 22;
  const int n = tile_count_at_level(id.z);
  if (id.x < 0)
    id.x = 0;
  if (id.x >= n)
    id.x = n - 1;
  if (id.y < 0)
    id.y = 0;
  if (id.y >= n)
    id.y = n - 1;
}

// Lon/lat (radians) -> tile containing that point at level z (TMS/ArcGIS row from north).
inline Tile_id lon_lat_to_tile(double lon_rad, double lat_rad, int z)
{
  Tile_id id;
  id.z = z;
  if (z < 0)
  {
    id.z = 0;
    return id;
  }

  const double lon = wrap_lon_rad(lon_rad);
  // Web Mercator latitude clamp (~85.05112878 deg).
  const double max_lat = 2.0 * std::atan(std::exp(c_pi)) - c_half_pi;
  double       lat     = clamp_lat_rad(lat_rad);
  if (lat > max_lat)
    lat = max_lat;
  if (lat < -max_lat)
    lat = -max_lat;

  const double n     = static_cast<double>(tile_count_at_level(z));
  const double x_norm = (lon + c_pi) / c_two_pi;
  const double merc_y =
      std::log(std::tan(c_pi * 0.25 + lat * 0.5)); // atanh(sin(lat)) form via tan
  const double y_norm = 0.5 - merc_y / c_two_pi;

  id.x = static_cast<int>(std::floor(x_norm * n));
  id.y = static_cast<int>(std::floor(y_norm * n));
  clamp_tile_id(id);
  return id;
}

inline Lon_lat_bounds tile_lon_lat_bounds(const Tile_id& id)
{
  Lon_lat_bounds b;
  const double   n = static_cast<double>(tile_count_at_level(id.z));
  b.west_lon_rad   = id.x / n * c_two_pi - c_pi;
  b.east_lon_rad   = (id.x + 1) / n * c_two_pi - c_pi;

  const double north_merc = c_pi * (1.0 - 2.0 * static_cast<double>(id.y) / n);
  const double south_merc = c_pi * (1.0 - 2.0 * static_cast<double>(id.y + 1) / n);
  b.north_lat_rad         = std::atan(std::sinh(north_merc));
  b.south_lat_rad         = std::atan(std::sinh(south_merc));
  return b;
}

inline Tile_id parent_tile(const Tile_id& id)
{
  if (id.z <= 0)
    return id;
  return Tile_id{id.z - 1, id.y / 2, id.x / 2};
}

// Map descendant tile UVs [0,1] into an ancestor texture (same Web Mercator scheme).
struct Tile_uv_rect
{
  double u_offset = 0.0;
  double v_offset = 0.0;
  double uv_scale = 1.0;
};

inline Tile_uv_rect tile_uv_rect_in_ancestor(const Tile_id& descendant, const Tile_id& ancestor)
{
  Tile_uv_rect r;
  if (descendant.z < ancestor.z)
    return r;
  const int dz = descendant.z - ancestor.z;
  if (dz == 0)
    return r;

  const int cells   = 1 << dz;
  const int local_x = descendant.x - ancestor.x * cells;
  const int local_y = descendant.y - ancestor.y * cells;
  r.uv_scale = 1.0 / static_cast<double>(cells);
  r.u_offset = static_cast<double>(local_x) * r.uv_scale;
  r.v_offset = static_cast<double>(local_y) * r.uv_scale;
  return r;
}

// Sample lon/lat within a tile: u,v in [0,1] (v=0 at north edge, matching imagery).
inline void tile_uv_to_lon_lat(const Tile_id& id, double u, double v, double& lon_rad, double& lat_rad)
{
  const Lon_lat_bounds b = tile_lon_lat_bounds(id);
  lon_rad                = b.west_lon_rad + u * (b.east_lon_rad - b.west_lon_rad);

  // Interpolate in mercator Y so grid matches Web Mercator tile samples.
  const double n          = static_cast<double>(tile_count_at_level(id.z));
  const double north_merc = c_pi * (1.0 - 2.0 * static_cast<double>(id.y) / n);
  const double south_merc = c_pi * (1.0 - 2.0 * static_cast<double>(id.y + 1) / n);
  const double merc       = north_merc + v * (south_merc - north_merc);
  lat_rad                 = std::atan(std::sinh(merc));
}
} // namespace geo
