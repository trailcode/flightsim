#pragma once

#include "web_mercator.h"
#include "lerc_decoder.h"

#include <cstdint>
#include <vector>

namespace tiles
{
struct Mesh_terrain_vertex
{
  float px, py, pz;
  float u, v;
};

struct Mesh_terrain
{
  std::vector<Mesh_terrain_vertex> vertices; // positions relative to origin_ecef
  std::vector<std::uint32_t>       indices;
  geo::Tile_id                     tile_id{};
  double                           origin_x = 0.0;
  double                           origin_y = 0.0;
  double                           origin_z = 0.0;
};

// Build a grid mesh for a Web Mercator tile. elevation may be null (sea-level sphere).
// mesh_res: number of quads per edge (vertices = mesh_res+1). Typical 4, 8, or 16.
// elev_uv remaps mesh UV into an ancestor elevation grid (identity when exact).
Mesh_terrain build_mesh_terrain(const geo::Tile_id& tile, const Elevation_tile* elevation, int mesh_res,
                                geo::Tile_uv_rect elev_uv = {});
} // namespace tiles
