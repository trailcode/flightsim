#pragma once

#include "web_mercator.h"

#include <glm/glm.hpp>

namespace tiles
{
struct Mesh_terrain;
}

namespace globe
{
// Oriented box for a Web Mercator tile on the sphere (ENU axes at tile center).
struct Tile_obb
{
  glm::dvec3 center{0.0};
  glm::dvec3 axis[3]{}; // 0=east, 1=north, 2=up (unit)
  glm::dvec3 half{0.0}; // half-extents along axis[]
  glm::dvec3 corners[8]{};
};

// Sea-level box until a mesh is published; then the fitted box (used by cull / SSE / debug).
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
// Narrowphase: sea-level surface samples must overlap the NDC viewport (rejects fat OBBs
// that poke into the frustum while the tile surface is off-screen). Elevated meshes use
// the mesh-fitted OBB plus the close-up shortcut.
bool tile_frustum_visible(const geo::Tile_id& id, const Tile_obb& obb, const glm::dmat4& view_proj,
                          const glm::dvec3& eye_ecef);
} // namespace globe
