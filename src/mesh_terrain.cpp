#include "mesh_terrain.h"

#include "constants.h"
#include "ecef.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace tiles
{
namespace
{
float sample_height_(const Elevation_tile* elev, double u, double v)
{
  if (!elev || elev->width <= 0 || elev->height <= 0 || elev->heights_m.empty())
    return 0.0f;

  const double x  = u * static_cast<double>(elev->width - 1);
  const double y  = v * static_cast<double>(elev->height - 1);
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

struct Span_
{
  int x0 = 0;
  int x1 = 0;
  int y0 = 0;
  int y1 = 0;
};

Span_ span_at_(const geo::Tile_id& id, int z_ref)
{
  const int dz = z_ref - id.z;
  const int s  = 1 << std::max(0, dz);
  return Span_{id.x * s, (id.x + 1) * s, id.y * s, (id.y + 1) * s};
}

bool touch_x_east_(const Span_& a, const Span_& b, int n)
{
  if (a.x1 == b.x0)
    return true;

  if (n > 0 && a.x1 == n && b.x0 == 0)
    return true;

  return false;
}

double t_along_(int p, int p0, int p1)
{
  const int d = p1 - p0;
  if (d <= 0)
    return 0.0;

  return static_cast<double>(p - p0) / static_cast<double>(d);
}

int edge_vert_(int mesh_res, Tile_side side, int k)
{
  const int verts = mesh_res + 1;
  if (side == Tile_side::West)
    return k * verts;

  if (side == Tile_side::East)
    return k * verts + mesh_res;

  if (side == Tile_side::North)
    return k;

  return mesh_res * verts + k;
}

glm::dvec3 ecef_at_(const Mesh_terrain& m, int i)
{
  const Mesh_terrain_vertex& v = m.vertices[static_cast<std::size_t>(i)];
  return glm::dvec3(m.origin_x + static_cast<double>(v.px), m.origin_y + static_cast<double>(v.py),
                    m.origin_z + static_cast<double>(v.pz));
}

glm::dvec3 tri_normal_(const Mesh_terrain& m, int i0, int i1, int i2)
{
  const glm::dvec3 p0 = ecef_at_(m, i0);
  const glm::dvec3 p1 = ecef_at_(m, i1);
  const glm::dvec3 p2 = ecef_at_(m, i2);
  return glm::cross(p1 - p0, p2 - p0);
}

void build_incident_(const Mesh_terrain& m, std::vector<std::vector<int>>& incident)
{
  incident.assign(m.vertices.size(), {});
  const int ntri = static_cast<int>(m.indices.size() / 3);
  for (int t = 0; t < ntri; ++t)
  {
    const int base = t * 3;
    for (int k = 0; k < 3; ++k)
    {
      const int vi = static_cast<int>(m.indices[static_cast<std::size_t>(base + k)]);
      if (vi >= 0 && vi < static_cast<int>(incident.size()))
        incident[static_cast<std::size_t>(vi)].push_back(t);
    }
  }
}

void add_tri_(const Mesh_terrain& m, int tri, glm::dvec3& acc)
{
  const int base = tri * 3;
  const int i0   = static_cast<int>(m.indices[static_cast<std::size_t>(base)]);
  const int i1   = static_cast<int>(m.indices[static_cast<std::size_t>(base + 1)]);
  const int i2   = static_cast<int>(m.indices[static_cast<std::size_t>(base + 2)]);
  acc += tri_normal_(m, i0, i1, i2);
}

void add_incident_(const Mesh_terrain& m, const std::vector<std::vector<int>>& incident, int vi, glm::dvec3& acc)
{
  if (vi < 0 || vi >= static_cast<int>(incident.size()))
    return;

  for (int tri : incident[static_cast<std::size_t>(vi)])
    add_tri_(m, tri, acc);
}

void add_edge_segment_(const Mesh_terrain& m, const std::vector<std::vector<int>>& incident, int v0, int v1,
                       glm::dvec3& acc)
{
  if (v0 < 0 || v0 >= static_cast<int>(incident.size()))
    return;

  for (int tri : incident[static_cast<std::size_t>(v0)])
  {
    const int base = tri * 3;
    bool      has  = false;
    for (int k = 0; k < 3; ++k)
      if (static_cast<int>(m.indices[static_cast<std::size_t>(base + k)]) == v1)
      {
        has = true;
        break;
      }
    
    if (has)
      add_tri_(m, tri, acc);
  }
}

void add_own_triangles_(const Mesh_terrain& m, std::vector<glm::dvec3>& acc)
{
  const int ntri = static_cast<int>(m.indices.size() / 3);
  for (int t = 0; t < ntri; ++t)
  {
    const int base = t * 3;
    const int i0   = static_cast<int>(m.indices[static_cast<std::size_t>(base)]);
    const int i1   = static_cast<int>(m.indices[static_cast<std::size_t>(base + 1)]);
    const int i2   = static_cast<int>(m.indices[static_cast<std::size_t>(base + 2)]);
    const glm::dvec3 fn = tri_normal_(m, i0, i1, i2);
    if (i0 >= 0 && i0 < static_cast<int>(acc.size()))
      acc[static_cast<std::size_t>(i0)] += fn;

    if (i1 >= 0 && i1 < static_cast<int>(acc.size()))
      acc[static_cast<std::size_t>(i1)] += fn;

    if (i2 >= 0 && i2 < static_cast<int>(acc.size()))
      acc[static_cast<std::size_t>(i2)] += fn;
  }
}

void add_neighbor_contact_(Mesh_terrain& mesh, std::vector<glm::dvec3>& acc, const Mesh_terrain& nbr,
                           const std::vector<std::vector<int>>& nbr_inc, const Tile_contact& c)
{
  const int our_res = mesh.mesh_res;
  const int nbr_res = nbr.mesh_res;
  if (our_res < 1 || nbr_res < 1)
    return;

  const double a_span = c.a_t1 - c.a_t0;
  for (int k = 0; k <= our_res; ++k)
  {
    const double t = static_cast<double>(k) / static_cast<double>(our_res);
    if (t + 1e-9 < c.a_t0 || t - 1e-9 > c.a_t1)
      continue;

    double nbr_t = c.b_t0;
    if (std::abs(a_span) > 1e-12)
      nbr_t = c.b_t0 + (t - c.a_t0) / a_span * (c.b_t1 - c.b_t0);

    const int          our_i = edge_vert_(our_res, c.a_side, k);
    glm::dvec3&        slot  = acc[static_cast<std::size_t>(our_i)];
    const double       snap  = 0.51 / static_cast<double>(nbr_res);
    const int          nk    = static_cast<int>(std::lround(nbr_t * static_cast<double>(nbr_res)));
    const double       nk_t  = static_cast<double>(nk) / static_cast<double>(nbr_res);
    if (nk >= 0 && nk <= nbr_res && std::abs(nk_t - nbr_t) <= snap)
      add_incident_(nbr, nbr_inc, edge_vert_(nbr_res, c.b_side, nk), slot);
    else
    {
      int k0 = static_cast<int>(std::floor(nbr_t * static_cast<double>(nbr_res)));
      if (k0 < 0)
        k0 = 0;

      if (k0 > nbr_res - 1)
        k0 = nbr_res - 1;

      const int k1 = k0 + 1;
      add_edge_segment_(nbr, nbr_inc, edge_vert_(nbr_res, c.b_side, k0), edge_vert_(nbr_res, c.b_side, k1), slot);
    }
  }
}

void fill_mesh_line_indices_(Mesh_terrain& mesh)
{
  const int mesh_res = mesh.mesh_res;
  if (mesh_res < 1)
    mesh.line_indices.clear();
  else
  {
    const int verts = mesh_res + 1;
    mesh.line_indices.clear();
    mesh.line_indices.reserve(static_cast<std::size_t>(verts) * static_cast<std::size_t>(mesh_res) * 4u);
    for (int j = 0; j <= mesh_res; ++j)
    {
      for (int i = 0; i < mesh_res; ++i)
      {
        const std::uint32_t a = static_cast<std::uint32_t>(j * verts + i);
        mesh.line_indices.push_back(a);
        mesh.line_indices.push_back(a + 1);
      }
    }
    for (int i = 0; i <= mesh_res; ++i)
    {
      for (int j = 0; j < mesh_res; ++j)
      {
        const std::uint32_t a = static_cast<std::uint32_t>(j * verts + i);
        mesh.line_indices.push_back(a);
        mesh.line_indices.push_back(a + static_cast<std::uint32_t>(verts));
      }
    }
  }
}
} // namespace

Tile_contact tile_contact(const geo::Tile_id& a, const geo::Tile_id& b)
{
  Tile_contact out{};
  if (a == b)
    return out;

  if (a.z < 0 || b.z < 0)
    return out;

  const int   z_ref = std::max(a.z, b.z);
  const int   n     = geo::tile_count_at_level(z_ref);
  const Span_ sa    = span_at_(a, z_ref);
  const Span_ sb    = span_at_(b, z_ref);

  const int y0 = std::max(sa.y0, sb.y0);
  const int y1 = std::min(sa.y1, sb.y1);
  const int x0 = std::max(sa.x0, sb.x0);
  const int x1 = std::min(sa.x1, sb.x1);
  const bool y_ov = y1 > y0;
  const bool x_ov = x1 > x0;
  if (x_ov && y_ov)
    return out;

  const bool east  = touch_x_east_(sa, sb, n);
  const bool west  = touch_x_east_(sb, sa, n);
  const bool north = sa.y0 == sb.y1;
  const bool south = sa.y1 == sb.y0;

  if (east && y_ov)
  {
    out.valid  = true;
    out.a_side = Tile_side::East;
    out.b_side = Tile_side::West;
    out.a_t0   = t_along_(y0, sa.y0, sa.y1);
    out.a_t1   = t_along_(y1, sa.y0, sa.y1);
    out.b_t0   = t_along_(y0, sb.y0, sb.y1);
    out.b_t1   = t_along_(y1, sb.y0, sb.y1);
    return out;
  }

  if (west && y_ov)
  {
    out.valid  = true;
    out.a_side = Tile_side::West;
    out.b_side = Tile_side::East;
    out.a_t0   = t_along_(y0, sa.y0, sa.y1);
    out.a_t1   = t_along_(y1, sa.y0, sa.y1);
    out.b_t0   = t_along_(y0, sb.y0, sb.y1);
    out.b_t1   = t_along_(y1, sb.y0, sb.y1);
    return out;
  }

  if (north && x_ov)
  {
    out.valid  = true;
    out.a_side = Tile_side::North;
    out.b_side = Tile_side::South;
    out.a_t0   = t_along_(x0, sa.x0, sa.x1);
    out.a_t1   = t_along_(x1, sa.x0, sa.x1);
    out.b_t0   = t_along_(x0, sb.x0, sb.x1);
    out.b_t1   = t_along_(x1, sb.x0, sb.x1);
    return out;
  }

  if (south && x_ov)
  {
    out.valid  = true;
    out.a_side = Tile_side::South;
    out.b_side = Tile_side::North;
    out.a_t0   = t_along_(x0, sa.x0, sa.x1);
    out.a_t1   = t_along_(x1, sa.x0, sa.x1);
    out.b_t0   = t_along_(x0, sb.x0, sb.x1);
    out.b_t1   = t_along_(x1, sb.x0, sb.x1);
    return out;
  }

  out.corner = true;
  if (east && north)
  {
    out.valid  = true;
    out.a_side = Tile_side::East;
    out.b_side = Tile_side::West;
    out.a_t0 = out.a_t1 = 0.0;
    out.b_t0 = out.b_t1 = 1.0;
    return out;
  }

  if (east && south)
  {
    out.valid  = true;
    out.a_side = Tile_side::East;
    out.b_side = Tile_side::West;
    out.a_t0 = out.a_t1 = 1.0;
    out.b_t0 = out.b_t1 = 0.0;
    return out;
  }

  if (west && north)
  {
    out.valid  = true;
    out.a_side = Tile_side::West;
    out.b_side = Tile_side::East;
    out.a_t0 = out.a_t1 = 0.0;
    out.b_t0 = out.b_t1 = 1.0;
    return out;
  }

  if (west && south)
  {
    out.valid  = true;
    out.a_side = Tile_side::West;
    out.b_side = Tile_side::East;
    out.a_t0 = out.a_t1 = 1.0;
    out.b_t0 = out.b_t1 = 0.0;
    return out;
  }

  return out;
}

void apply_smooth_normals(Mesh_terrain& mesh, const Mesh_terrain* const* neighbors, int neighbor_count)
{
  const int nverts = static_cast<int>(mesh.vertices.size());
  if (nverts < 3 || mesh.indices.size() < 3)
    return;

  if (mesh.mesh_res < 1)
  {
    const int root = static_cast<int>(std::lround(std::sqrt(static_cast<double>(nverts))));
    mesh.mesh_res  = std::max(1, root - 1);
  }

  std::vector<glm::dvec3> acc(static_cast<std::size_t>(nverts), glm::dvec3(0.0));
  add_own_triangles_(mesh, acc);

  if (neighbors && neighbor_count > 0)
    for (int n = 0; n < neighbor_count; ++n)
    {
      const Mesh_terrain* nbr = neighbors[n];
      if (!nbr || nbr->vertices.empty() || nbr->indices.size() < 3)
        continue;

      const Tile_contact c = tile_contact(mesh.tile_id, nbr->tile_id);
      if (!c.valid)
        continue;

      std::vector<std::vector<int>> nbr_inc;
      build_incident_(*nbr, nbr_inc);
      add_neighbor_contact_(mesh, acc, *nbr, nbr_inc, c);
    }

  for (int i = 0; i < nverts; ++i)
  {
    Mesh_terrain_vertex& vtx = mesh.vertices[static_cast<std::size_t>(i)];
    const glm::dvec3     n   = acc[static_cast<std::size_t>(i)];
    const double         len = glm::length(n);
    if (len < 1e-20)
    {
      const glm::dvec3 p = ecef_at_(mesh, i);
      const glm::dvec3 r = glm::normalize(p);
      vtx.nx             = static_cast<float>(r.x);
      vtx.ny             = static_cast<float>(r.y);
      vtx.nz             = static_cast<float>(r.z);
    }
    else
    {
      vtx.nx = static_cast<float>(n.x / len);
      vtx.ny = static_cast<float>(n.y / len);
      vtx.nz = static_cast<float>(n.z / len);
    }
  }
}

Mesh_terrain build_mesh_terrain(const geo::Tile_id& tile, const Elevation_tile* elevation, int mesh_res,
                                geo::Tile_uv_rect elev_uv)
{
  Mesh_terrain mesh;
  mesh.tile_id = tile;
  if (mesh_res < 1)
    mesh_res = 1;

  mesh.mesh_res = mesh_res;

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
      vtx.nx = 0.0f;
      vtx.ny = 0.0f;
      vtx.nz = 0.0f;
      vtx.u  = static_cast<float>(u);
      vtx.v  = static_cast<float>(v);
    }
  }

  mesh.indices.reserve(static_cast<std::size_t>(mesh_res) * static_cast<std::size_t>(mesh_res) * 6u);
  for (int j = 0; j < mesh_res; ++j)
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

  apply_smooth_normals(mesh, nullptr, 0);
  fill_mesh_line_indices_(mesh);
  return mesh;
}

namespace
{
bool ray_triangle_(const glm::dvec3& o, const glm::dvec3& d, const glm::dvec3& v0, const glm::dvec3& v1,
                   const glm::dvec3& v2, double& t_out)
{
  const glm::dvec3 e1  = v1 - v0;
  const glm::dvec3 e2  = v2 - v0;
  const glm::dvec3 pvec = glm::cross(d, e2);
  const double     det  = glm::dot(e1, pvec);
  if (std::abs(det) < 1e-18)
    return false;

  const double     inv = 1.0 / det;
  const glm::dvec3 tvec = o - v0;
  const double     u    = inv * glm::dot(tvec, pvec);
  if (u < 0.0 || u > 1.0)
    return false;

  const glm::dvec3 qvec = glm::cross(tvec, e1);
  const double     v    = inv * glm::dot(d, qvec);
  if (v < 0.0 || u + v > 1.0)
    return false;

  const double t = inv * glm::dot(e2, qvec);
  if (t < 1e-6)
    return false;

  t_out = t;
  return true;
}
} // namespace

bool ray_hit_mesh_terrain(const Mesh_terrain& mesh, const glm::dvec3& origin, const glm::dvec3& dir, double& t_hit)
{
  if (mesh.indices.size() < 3 || mesh.vertices.empty())
    return false;

  const glm::dvec3 org(mesh.origin_x, mesh.origin_y, mesh.origin_z);
  bool             any  = false;
  double           best = 0.0;
  for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
  {
    const std::uint32_t ia = mesh.indices[i];
    const std::uint32_t ib = mesh.indices[i + 1];
    const std::uint32_t ic = mesh.indices[i + 2];
    if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() || ic >= mesh.vertices.size())
      continue;
    const Mesh_terrain_vertex& a = mesh.vertices[ia];
    const Mesh_terrain_vertex& b = mesh.vertices[ib];
    const Mesh_terrain_vertex& c = mesh.vertices[ic];
    const glm::dvec3           v0 = org + glm::dvec3(a.px, a.py, a.pz);
    const glm::dvec3           v1 = org + glm::dvec3(b.px, b.py, b.pz);
    const glm::dvec3           v2 = org + glm::dvec3(c.px, c.py, c.pz);
    double                     t  = 0.0;
    if (!ray_triangle_(origin, dir, v0, v1, v2, t))
      continue;
    if (!any || t < best)
    {
      best = t;
      any  = true;
    }
  }
  if (!any)
    return false;

  t_hit = best;
  return true;
}
} // namespace tiles
