#pragma once

#include "web_mercator.h"
#include "lerc_decoder.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace tiles
{
struct Mesh_terrain_vertex
{
  float px, py, pz;
  float nx, ny, nz;
  float u, v;
};

struct Mesh_terrain
{
  std::vector<Mesh_terrain_vertex> vertices; // positions relative to origin_ecef
  std::vector<std::uint32_t>       indices;
  std::vector<std::uint32_t>       line_indices; // wireframe line list (pairs)
  geo::Tile_id                     tile_id{};
  int                              mesh_res = 0;
  double                           origin_x = 0.0;
  double                           origin_y = 0.0;
  double                           origin_z = 0.0;
};

enum class Tile_side : int
{
  West  = 0,
  East  = 1,
  North = 2,
  South = 3,
};

// How two Web Mercator tiles touch (edge, partial edge at mixed zoom, or corner).
struct Tile_contact
{
  bool      valid  = false;
  bool      corner = false;
  Tile_side a_side = Tile_side::West;
  Tile_side b_side = Tile_side::East;
  double    a_t0   = 0.0;
  double    a_t1   = 1.0;
  double    b_t0   = 0.0;
  double    b_t1   = 1.0;
};

Tile_contact tile_contact(const geo::Tile_id& a, const geo::Tile_id& b);

// Build a grid mesh for a Web Mercator tile. elevation may be null (sea-level sphere).
// mesh_res: number of quads per edge (vertices = mesh_res+1). Typical 4, 8, or 16.
// elev_uv remaps mesh UV into an ancestor elevation grid (identity when exact).
// Intra-tile smooth normals are filled; pass neighbors to apply_smooth_normals for seams.
Mesh_terrain build_mesh_terrain(const geo::Tile_id& tile, const Elevation_tile* elevation, int mesh_res,
                                geo::Tile_uv_rect elev_uv = {});

// Area-weighted average of connected triangle normals (ECEF). `neighbors` are adjacent
// drawn tiles (same z, children, or coarser parent fallback). Null/empty is intra-tile only.
void apply_smooth_normals(Mesh_terrain& mesh, const Mesh_terrain* const* neighbors, int neighbor_count);

// Closest ray hit on the mesh (ECEF). t_hit is distance along a unit dir. Both faces count.
bool ray_hit_mesh_terrain(const Mesh_terrain& mesh, const glm::dvec3& origin, const glm::dvec3& dir, double& t_hit);
} // namespace tiles
