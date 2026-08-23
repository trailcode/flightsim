#pragma once

#include "web_mercator.h"

#include <glm/glm.hpp>

#include <vector>

namespace tiles
{
struct Mesh_terrain;
class Tile_cache;
} // namespace tiles

namespace globe
{
// Oriented box for a Web Mercator tile on the sphere (ENU axes at tile center).
struct Tile_obb
{
  glm::dvec3 center{0.0};
  glm::dvec3 axis[3]{}; // 0=east, 1=north, 2=up (unit)
  glm::dvec3 half{0.0}; // half-extents along axis[]
  glm::dvec3 corners[8]{};
  // Geodetic heights used by frustum surface samples (0/0 = sea-level). Unmeshed: ancestor
  // elevation range or Terrain3D fallback. Mesh-fitted: ENU-z of the vertices before recenter.
  double height_min_m = 0.0;
  double height_max_m = 0.0;
};

// When enabled, unmeshed boxes extend ENU-Z by a height range (decoded ancestor elevation
// from `cache`, else Terrain3D min/max). Mesh-fitted boxes are unchanged. Null `cache` is
// fallback-only. Imagery SSE still uses the horizontal footprint.
void                      set_unmeshed_obb_height_pad(bool enabled, tiles::Tile_cache* cache);
void                      begin_unmeshed_obb_height_frame();
std::vector<geo::Tile_id> take_unmeshed_obb_elevation_ids();

// Sea-level / height-padded box until a mesh is published; then the fitted box.
Tile_obb make_tile_obb(const geo::Tile_id& id);
void     set_tile_obb_from_mesh(const geo::Tile_id& id, const tiles::Mesh_terrain& mesh);

// True if the tile's lon/lat rectangle intersects the visible spherical cap around the eye nadir.
bool tile_horizon_visible(const geo::Tile_id& id, const glm::dvec3& eye_ecef);

// Project OBB corners with view-proj (ECEF). Returns false if all corners are behind the near plane.
// On success, writes axis-aligned screen-pixel bounds (y down, origin top-left).
bool project_tile_obb_screen(const Tile_obb& obb, const glm::dmat4& view_proj, int viewport_w, int viewport_h,
                             double& out_min_x, double& out_min_y, double& out_max_x, double& out_max_y);

// Closest point on the OBB to p (p itself when inside). Face/edge hits can be nearer than any corner.
glm::dvec3 tile_obb_closest_point(const Tile_obb& obb, const glm::dvec3& p);

// Min/max signed depth along unit `forward` (view-space z if forward is the look direction).
void tile_obb_view_depth_range(const Tile_obb& obb, const glm::dvec3& eye, const glm::dvec3& forward, double& out_min_z,
                               double& out_max_z);

// Screen-space error proxy: max projected OBB AABB extent in pixels.
double tile_obb_sse_pixels(const Tile_obb& obb, const glm::dmat4& view_proj, int viewport_w, int viewport_h);

// True if the tile may intersect the view frustum. Broadphase: OBB vs side planes.
// Narrowphase: surface samples at height_min/max must overlap the NDC viewport (rejects fat
// OBBs that poke into the frustum while the surface is off-screen). Coarse tiles (lon/lat
// span > 20 deg) and the tile under the eye skip the OBB tests. Close-up uses the horizontal
// footprint so a tall height pad does not skip narrowphase for distant tiles.
bool tile_frustum_visible(const geo::Tile_id& id, const Tile_obb& obb, const glm::dmat4& view_proj, const glm::dvec3& eye_ecef);
} // namespace globe
