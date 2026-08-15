#include "mesh_terrain.h"

#include "constants.h"
#include "ecef.h"

#include <algorithm>
#include <cmath>

namespace tiles
{
namespace
{
float sample_height_(const Elevation_tile* elev, double u, double v)
{
  if (!elev || elev->width <= 0 || elev->height <= 0 || elev->heights_m.empty())
    return 0.0f;

  const double x = u * static_cast<double>(elev->width - 1);
  const double y = v * static_cast<double>(elev->height - 1);
  const int    x0 = static_cast<int>(std::floor(x));
  const int    y0 = static_cast<int>(std::floor(y));
  const int    x1 = std::min(x0 + 1, elev->width - 1);
  const int    y1 = std::min(y0 + 1, elev->height - 1);
  const double tx = x - x0;
  const double ty = y - y0;

  auto at = [&](int ix, int iy) -> float
  {
    const float h = elev->heights_m[static_cast<std::size_t>(iy) * static_cast<std::size_t>(elev->width) +
                                    static_cast<std::size_t>(ix)];
    if (h <= elev->no_data + 1.0f)
      return 0.0f;
    return h;
  };

  const float h00 = at(x0, y0);
  const float h10 = at(x1, y0);
  const float h01 = at(x0, y1);
  const float h11 = at(x1, y1);
  const float h0  = static_cast<float>(h00 * (1.0 - tx) + h10 * tx);
  const float h1  = static_cast<float>(h01 * (1.0 - tx) + h11 * tx);
  return static_cast<float>(h0 * (1.0 - ty) + h1 * ty);
}
} // namespace

Mesh_terrain build_mesh_terrain(const geo::Tile_id& tile, const Elevation_tile* elevation, int mesh_res,
                                geo::Tile_uv_rect elev_uv)
{
  Mesh_terrain mesh;
  mesh.tile_id = tile;
  if (mesh_res < 1)
    mesh_res = 1;

  const int verts = mesh_res + 1;
  mesh.vertices.resize(static_cast<std::size_t>(verts) * static_cast<std::size_t>(verts));

  // Tile center as local origin (float-safe offsets).
  {
    double lon = 0.0, lat = 0.0;
    geo::tile_uv_to_lon_lat(tile, 0.5, 0.5, lon, lat);
    const auto origin = geo::geodetic_to_ecef(geo::Geodetic{lat, lon, 0.0});
    mesh.origin_x     = origin.x;
    mesh.origin_y     = origin.y;
    mesh.origin_z     = origin.z;
  }

  for (int j = 0; j < verts; ++j)
  {
    const double v = static_cast<double>(j) / static_cast<double>(mesh_res);
    for (int i = 0; i < verts; ++i)
    {
      const double u = static_cast<double>(i) / static_cast<double>(mesh_res);
      double       lon = 0.0, lat = 0.0;
      geo::tile_uv_to_lon_lat(tile, u, v, lon, lat);
      const double eu   = elev_uv.u_offset + u * elev_uv.uv_scale;
      const double ev   = elev_uv.v_offset + v * elev_uv.uv_scale;
      const float  h    = sample_height_(elevation, eu, ev);
      const auto   ecef = geo::geodetic_to_ecef(geo::Geodetic{lat, lon, static_cast<double>(h)});
      Mesh_terrain_vertex& vtx =
          mesh.vertices[static_cast<std::size_t>(j) * static_cast<std::size_t>(verts) + static_cast<std::size_t>(i)];
      vtx.px = static_cast<float>(ecef.x - mesh.origin_x);
      vtx.py = static_cast<float>(ecef.y - mesh.origin_y);
      vtx.pz = static_cast<float>(ecef.z - mesh.origin_z);
      vtx.u  = static_cast<float>(u);
      vtx.v  = static_cast<float>(v);
    }
  }

  mesh.indices.reserve(static_cast<std::size_t>(mesh_res) * static_cast<std::size_t>(mesh_res) * 6u);
  for (int j = 0; j < mesh_res; ++j)
  {
    for (int i = 0; i < mesh_res; ++i)
    {
      const std::uint32_t i0 = static_cast<std::uint32_t>(j * verts + i);
      const std::uint32_t i1 = i0 + 1;
      const std::uint32_t i2 = i0 + static_cast<std::uint32_t>(verts);
      const std::uint32_t i3 = i2 + 1;
      // CCW when viewed from outside the sphere (i east, j south).
      mesh.indices.push_back(i0);
      mesh.indices.push_back(i2);
      mesh.indices.push_back(i1);
      mesh.indices.push_back(i1);
      mesh.indices.push_back(i2);
      mesh.indices.push_back(i3);
    }
  }
  return mesh;
}
} // namespace tiles
