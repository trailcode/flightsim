#pragma once

#include "geo/web_mercator.h"
#include "tiles/lerc_decoder.h"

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

// Build a grid mesh for a Web Mercator tile. heights may be empty (sea-level sphere).
// mesh_res: number of quads per edge (vertices = mesh_res+1). Typical 32 or 64.
Mesh_terrain build_mesh_terrain(const geo::Tile_id& tile, const Elevation_tile* elevation, int mesh_res);
} // namespace tiles
