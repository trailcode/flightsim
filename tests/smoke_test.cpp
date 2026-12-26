#include <gtest/gtest.h>

#include "globe_camera.h"
#include "constants.h"
#include "ecef.h"
#include "web_mercator.h"
#include "tile_obb.h"
#include "tile_selector.h"
#include "globe_renderer.h"
#include "renderer.h"
#include "basemap_config.h"
#include "config_download.h"
#include "http_client.h"
#include "tile_cache.h"
#include "tile_store.h"
#include "tile_manifest.h"
#include "decoder_imagery.h"
#include "mesh_terrain.h"
#include "job_cpu.h"
#include "camera_path.h"
#include "prefs_cache.h"
#include "prefs_ui.h"
#include "prefs_session.h"
#include "hist_viewport.h"
#include "buildings_osm.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <glm/glm.hpp>
#include <iterator>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

TEST(flightsimSmoke, Truth) { EXPECT_TRUE(true); }

TEST(flightsimSmoke, GlmBasics)
{
  const glm::vec3 a(1.0f, 2.0f, 3.0f);
  const glm::vec3 b(1.0f, 1.0f, 1.0f);
  EXPECT_EQ(a + b, glm::vec3(2.0f, 3.0f, 4.0f));
}

TEST(Renderer, ClearColorRoundTrip)
{
  Renderer        r;
  const glm::vec4 c(0.1f, 0.2f, 0.3f, 1.0f);
  r.set_clear_color(c);
  EXPECT_EQ(r.get_clear_color(), c);
}

TEST(Geo, EcefRoundTripEquator)
{
  const geo::Geodetic g{0.0, 0.0, 0.1};
  const glm::dvec3    ecef = geo::geodetic_to_ecef(g);
  const geo::Geodetic back = geo::ecef_to_geodetic(ecef);
  EXPECT_NEAR(back.lat_rad, 0.0, 1e-9);
  EXPECT_NEAR(back.lon_rad, 0.0, 1e-9);
  EXPECT_NEAR(back.height_m, 0.1, 1e-9);
  EXPECT_NEAR(glm::length(ecef), geo::c_earth_radius + 0.1, 1e-9);
}

TEST(Geo, EcefRoundTripLatLon)
{
  const geo::Geodetic g{40.0 * geo::c_deg_to_rad, -105.0 * geo::c_deg_to_rad, 0.0};
  const glm::dvec3    ecef = geo::geodetic_to_ecef(g);
  const geo::Geodetic back = geo::ecef_to_geodetic(ecef);
  EXPECT_NEAR(back.lat_rad, g.lat_rad, 1e-9);
  EXPECT_NEAR(back.lon_rad, g.lon_rad, 1e-9);
  EXPECT_NEAR(back.height_m, g.height_m, 1e-9);
  EXPECT_NEAR(glm::length(ecef), geo::c_earth_radius, 1e-9);
}

TEST(Geo, WebMercatorTileZero)
{
  const geo::Tile_id id = geo::lon_lat_to_tile(0.0, 0.0, 0);
  EXPECT_EQ(id.z, 0);
  EXPECT_EQ(id.x, 0);
  EXPECT_EQ(id.y, 0);

  const geo::Lon_lat_bounds b = geo::tile_lon_lat_bounds(id);
  EXPECT_NEAR(b.west_lon_rad, -geo::c_pi, 1e-9);
  EXPECT_NEAR(b.east_lon_rad, geo::c_pi, 1e-9);
}

TEST(Geo, WebMercatorTileKnown)
{
  // Lon 0, lat 0 at z=1 should be near tile (1, 0, 0) or (1, 1, 0) depending on exact center.
  const geo::Tile_id id = geo::lon_lat_to_tile(0.0, 0.0, 1);
  EXPECT_EQ(id.z, 1);
  EXPECT_TRUE(id.x == 0 || id.x == 1);
  EXPECT_TRUE(id.y == 0 || id.y == 1);

  const geo::Lon_lat_bounds b = geo::tile_lon_lat_bounds({2, 1, 1});
  EXPECT_LT(b.west_lon_rad, b.east_lon_rad);
  EXPECT_LT(b.south_lat_rad, b.north_lat_rad);
}

TEST(Geo, ParentTile)
{
  const geo::Tile_id p = geo::parent_tile({3, 5, 6});
  EXPECT_EQ(p.z, 2);
  EXPECT_EQ(p.x, 3);
  EXPECT_EQ(p.y, 2);
}

TEST(Geo, TileUvRectInAncestor)
{
  const geo::Tile_uv_rect self = geo::tile_uv_rect_in_ancestor({2, 1, 1}, {2, 1, 1});
  EXPECT_NEAR(self.u_offset, 0.0, 1e-12);
  EXPECT_NEAR(self.uv_scale, 1.0, 1e-12);

  // Child (z=2,x=1,y=0) is the east half of parent (z=1,x=0,y=0).
  const geo::Tile_uv_rect east = geo::tile_uv_rect_in_ancestor({2, 0, 1}, {1, 0, 0});
  EXPECT_NEAR(east.u_offset, 0.5, 1e-12);
  EXPECT_NEAR(east.v_offset, 0.0, 1e-12);
  EXPECT_NEAR(east.uv_scale, 0.5, 1e-12);

  // Two levels: (z=3,x=5,y=2) under (z=1,x=1,y=0) -> local (1,2) in 4x4.
  const geo::Tile_uv_rect deep = geo::tile_uv_rect_in_ancestor({3, 2, 5}, {1, 0, 1});
  EXPECT_NEAR(deep.uv_scale, 0.25, 1e-12);
  EXPECT_NEAR(deep.u_offset, 0.25, 1e-12); // local_x = 5 - 1*4 = 1
  EXPECT_NEAR(deep.v_offset, 0.50, 1e-12); // local_y = 2 - 0*4 = 2
}

TEST(Globe, TileObbClosestPointHitsFace)
{
  globe::Tile_obb obb;
  obb.center  = glm::dvec3(0.0);
  obb.axis[0] = glm::dvec3(1.0, 0.0, 0.0);
  obb.axis[1] = glm::dvec3(0.0, 1.0, 0.0);
  obb.axis[2] = glm::dvec3(0.0, 0.0, 1.0);
  obb.half    = glm::dvec3(10.0, 20.0, 30.0);

  const glm::dvec3 hit = globe::tile_obb_closest_point(obb, glm::dvec3(100.0, 0.0, 0.0));
  EXPECT_NEAR(hit.x, 10.0, 1e-9);
  EXPECT_NEAR(hit.y, 0.0, 1e-9);
  EXPECT_NEAR(hit.z, 0.0, 1e-9);

  const glm::dvec3 inside = globe::tile_obb_closest_point(obb, glm::dvec3(1.0, 2.0, 3.0));
  EXPECT_NEAR(inside.x, 1.0, 1e-9);
  EXPECT_NEAR(inside.y, 2.0, 1e-9);
  EXPECT_NEAR(inside.z, 3.0, 1e-9);
}

TEST(Globe, TileObbViewDepthRange)
{
  globe::Tile_obb obb;
  obb.center  = glm::dvec3(0.0, 100.0, 0.0);
  obb.axis[0] = glm::dvec3(1.0, 0.0, 0.0);
  obb.axis[1] = glm::dvec3(0.0, 1.0, 0.0);
  obb.axis[2] = glm::dvec3(0.0, 0.0, 1.0);
  obb.half    = glm::dvec3(10.0, 20.0, 30.0);

  double min_z = 0.0;
  double max_z = 0.0;
  globe::tile_obb_view_depth_range(obb, glm::dvec3(0.0), glm::dvec3(0.0, 1.0, 0.0), min_z, max_z);
  EXPECT_NEAR(min_z, 80.0, 1e-9);
  EXPECT_NEAR(max_z, 120.0, 1e-9);

  // Straddle: Euclidean closest point sits on the look plane (z=0) and is skipped by a
  // z<=0 test; corners in front are the far face. Support min is negative.
  obb.center = glm::dvec3(100.0, 50.0, 0.0);
  obb.half   = glm::dvec3(20.0, 80.0, 10.0);
  globe::tile_obb_view_depth_range(obb, glm::dvec3(0.0), glm::dvec3(0.0, 1.0, 0.0), min_z, max_z);
  EXPECT_LT(min_z, 0.0);
  EXPECT_GT(max_z, 0.0);
  const glm::dvec3 closest = globe::tile_obb_closest_point(obb, glm::dvec3(0.0));
  EXPECT_NEAR(glm::dot(closest, glm::dvec3(0.0, 1.0, 0.0)), 0.0, 1e-9);
}

TEST(Globe, TileObbHasExtent)
{
  const globe::Tile_obb obb = globe::make_tile_obb({2, 1, 1});
  EXPECT_GT(obb.half.x, 0.0);
  EXPECT_GT(obb.half.y, 0.0);
  EXPECT_GT(glm::length(obb.axis[0]), 0.9);
  EXPECT_NEAR(glm::dot(obb.axis[0], obb.axis[1]), 0.0, 1e-6);
}

TEST(Globe, TileObbSeaLevelIsThin)
{
  globe::set_unmeshed_obb_height_pad(false, nullptr);
  // Fine tiles have little sphere curvature; without a mesh they are not padded to Terrain3D max.
  const globe::Tile_obb obb = globe::make_tile_obb({14, 100, 100});
  EXPECT_GT(obb.half.z, 0.0);
  EXPECT_LT(obb.half.z, 200.0);
}

TEST(Globe, TileObbUnmeshedPadKeepsHorizontalExtent)
{
  const geo::Tile_id id{14, 104, 104};
  globe::set_unmeshed_obb_height_pad(false, nullptr);
  const globe::Tile_obb sea = globe::make_tile_obb(id);

  globe::set_unmeshed_obb_height_pad(true, nullptr);
  const globe::Tile_obb pad = globe::make_tile_obb(id);
  EXPECT_NEAR(pad.half.x, sea.half.x, 1.0);
  EXPECT_NEAR(pad.half.y, sea.half.y, 1.0);
  EXPECT_GT(pad.half.z, 4000.0);
  EXPECT_LT(pad.half.z, 5000.0);
  EXPECT_NEAR(pad.height_min_m, geo::c_terrain_height_min_m, 1e-9);
  EXPECT_NEAR(pad.height_max_m, geo::c_terrain_height_max_m, 1e-9);
  globe::set_unmeshed_obb_height_pad(false, nullptr);
}

TEST(Tiles, ElevationUvHeightRange)
{
  tiles::Elevation_tile elev;
  elev.width     = 2;
  elev.height    = 2;
  elev.no_data   = -9999.0f;
  elev.heights_m = {10.f, 40.f, 20.f, -9999.0f};

  double min_m = 0.0;
  double max_m = 0.0;
  ASSERT_TRUE(tiles::elevation_uv_height_range(elev, {}, min_m, max_m));
  EXPECT_NEAR(min_m, 10.0, 1e-6);
  EXPECT_NEAR(max_m, 40.0, 1e-6);
}

TEST(Globe, TileObbFitsMeshHeight)
{
  const geo::Tile_id id{14, 200, 300};
  (void)globe::make_tile_obb(id);

  tiles::Elevation_tile elev;
  elev.width                     = 2;
  elev.height                    = 2;
  elev.heights_m                 = {0.0f, 0.0f, 2000.0f, 2000.0f};
  const tiles::Mesh_terrain mesh = tiles::build_mesh_terrain(id, &elev, 4);
  globe::set_tile_obb_from_mesh(id, mesh);

  const globe::Tile_obb obb = globe::make_tile_obb(id);
  EXPECT_GT(obb.half.z, 800.0);
  EXPECT_LT(obb.half.z, 1600.0);
}

TEST(Globe, HorizonCullNadirVsFarSide)
{
  const glm::dvec3 eye(geo::c_earth_radius * 2.5, 0.0, 0.0); // above lat 0, lon 0

  // Tile under the nadir must be visible; a z=3 tile on the far side must be culled.
  EXPECT_TRUE(globe::tile_horizon_visible(geo::lon_lat_to_tile(0.0, 0.0, 3), eye));
  EXPECT_FALSE(globe::tile_horizon_visible(geo::lon_lat_to_tile(geo::c_pi * 0.999, 0.0, 3), eye));

  // Coarse ancestors of a visible region must never be horizon-culled.
  EXPECT_TRUE(globe::tile_horizon_visible(geo::Tile_id{0, 0, 0}, eye));
  EXPECT_TRUE(globe::tile_horizon_visible(geo::Tile_id{0, 0, 0}, glm::dvec3(geo::c_earth_radius + 2000.0, 0.0, 0.0)));
}

namespace
{
globe::Tile_select_params make_select_params_(const camera::Globe_camera& cam, int viewport_w, int viewport_h)
{
  globe::Tile_select_params params{};
  params.cam = &cam;
  params.view_proj =
      cam.projection_matrix(static_cast<double>(viewport_w) / static_cast<double>(viewport_h)) * cam.view_matrix();
  params.viewport_w = viewport_w;
  params.viewport_h = viewport_h;
  return params;
}

bool subtree_selected_(const geo::Tile_id& root, const std::unordered_set<geo::Tile_id, geo::Tile_id_hash>& selected)
{
  for (const geo::Tile_id& s : selected)
  {
    if (s.z < root.z)
      continue;
    geo::Tile_id a = s;
    while (a.z > root.z)
      a = geo::parent_tile(a);
    if (a == root)
      return true;
  }
  return false;
}

void expect_no_on_screen_sibling_holes_(const camera::Globe_camera& cam, const std::vector<geo::Tile_id>& tiles)
{
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> selected(tiles.begin(), tiles.end());
  const glm::dvec3                                    eye       = cam.eye_ecef();
  const glm::dmat4                                    view_proj = cam.projection_matrix(1280.0 / 720.0) * cam.view_matrix();
  for (const geo::Tile_id& s : tiles)
  {
    if (s.z == 0)
      continue;
    const geo::Tile_id parent = geo::parent_tile(s);
    if (selected.find(parent) != selected.end())
      continue;

    const geo::Tile_id ch[4] = {
        {parent.z + 1, parent.y * 2, parent.x * 2},
        {parent.z + 1, parent.y * 2, parent.x * 2 + 1},
        {parent.z + 1, parent.y * 2 + 1, parent.x * 2},
        {parent.z + 1, parent.y * 2 + 1, parent.x * 2 + 1},
    };
    for (const geo::Tile_id& c : ch)
    {
      const geo::Tile_id     under = geo::lon_lat_to_tile(cam.look_at_lon(), cam.look_at_lat(), c.z);
      const globe::Tile_obb  obb   = globe::make_tile_obb(c);
      const bool             on_screen =
          globe::tile_horizon_visible(c, eye) && (under == c || globe::tile_frustum_visible(c, obb, view_proj, eye));
      if (!subtree_selected_(c, selected) && on_screen)
        ADD_FAILURE() << "on-screen hole: missing sibling " << c.z << "/" << c.x << "/" << c.y << " of selected "
                      << s.z << "/" << s.x << "/" << s.y;
      else
        continue;
    }
  }
}
} // namespace

TEST(Globe, SelectTilesNeverEmptyWhenRotating)
{
  // Regression: rotating the globe used to horizon-cull the root tile and render nothing.
  camera::Globe_camera cam;
  for (int lat_deg = -80; lat_deg <= 80; lat_deg += 20)
  {
    for (int lon_deg = -180; lon_deg < 180; lon_deg += 30)
    {
      cam.set_view_lat_lon(lat_deg * geo::c_deg_to_rad, lon_deg * geo::c_deg_to_rad);
      cam.set_distance(geo::c_earth_radius * 2.5);

      const std::vector<geo::Tile_id> tiles = globe::select_tiles(make_select_params_(cam, 1280, 720), nullptr);
      EXPECT_FALSE(tiles.empty()) << "lat " << lat_deg << " lon " << lon_deg;
    }
  }
}

TEST(Globe, SelectTilesNeverEmptyWhenZoomedIn)
{
  // Regression: zooming close to the surface used to cull every tile.
  camera::Globe_camera cam;
  cam.set_view_lat_lon(40.0 * geo::c_deg_to_rad, -105.0 * geo::c_deg_to_rad);

  for (const double alt_m : {2.0e7, 1.0e6, 1.0e5, 1.0e4, 2.0e3, 600.0, 500.0})
  {
    cam.set_distance(geo::c_earth_radius + alt_m);

    globe::Tile_selector_stats      stats{};
    const std::vector<geo::Tile_id> tiles = globe::select_tiles(make_select_params_(cam, 1280, 720), &stats);
    EXPECT_FALSE(tiles.empty()) << "alt " << alt_m;
    EXPECT_LE(stats.tile_count, 1024) << "alt " << alt_m;
  }

  // Close-up views must actually refine, not fall back to coarse levels.
  cam.set_distance(geo::c_earth_radius + 2.0e3);
  globe::Tile_selector_stats stats{};
  globe::select_tiles(make_select_params_(cam, 1280, 720), &stats);
  EXPECT_GE(stats.selected_level_max, 10);

  cam.set_distance(geo::c_earth_radius + 500.0);
  globe::select_tiles(make_select_params_(cam, 1280, 720), &stats);
  EXPECT_FALSE(stats.tile_count == 0);
  EXPECT_GE(stats.selected_level_max, 14);
}

TEST(Globe, SelectTilesCloseUpDoesNotJumpToMaxZ)
{
  // Regression: eye inside a tall OBB made geometric SSE use dist = 1 m, so LOD jumped
  // from ~z18 to basemap max_z (22) and DFS spent the budget on a postage stamp.
  camera::Globe_camera cam;
  cam.set_view_lat_lon(40.0 * geo::c_deg_to_rad, -105.0 * geo::c_deg_to_rad);
  cam.set_distance(geo::c_earth_radius + 500.0);

  globe::Tile_select_params params = make_select_params_(cam, 1280, 720);
  params.max_z                     = 22;
  params.max_tiles                 = 1024;

  globe::Tile_selector_stats      stats{};
  const std::vector<geo::Tile_id> tiles = globe::select_tiles(params, &stats);
  EXPECT_FALSE(tiles.empty());
  EXPECT_GE(stats.tile_count, 16);
  EXPECT_GE(stats.selected_level_max, 14);
  EXPECT_LE(stats.selected_level_max, 20);
}

TEST(Globe, SelectTilesZoomInDoesNotCoarsenWithHeightPad)
{
  // Terrain3D fallback pad used to floor SSE by ellipsoid altitude and drop projected
  // SSE once a tile filled more than ~8 texels, so zooming in selected coarser parents.
  globe::set_unmeshed_obb_height_pad(true, nullptr);

  camera::Globe_camera cam;
  cam.set_view_lat_lon(40.0 * geo::c_deg_to_rad, -105.0 * geo::c_deg_to_rad);

  cam.set_distance(geo::c_earth_radius + 2000.0);
  globe::Tile_selector_stats far_stats{};
  globe::select_tiles(make_select_params_(cam, 1280, 720), &far_stats);

  cam.set_distance(geo::c_earth_radius + 500.0);
  globe::Tile_select_params near_p = make_select_params_(cam, 1280, 720);
  near_p.max_z                     = 22;
  globe::Tile_selector_stats near_stats{};
  globe::select_tiles(near_p, &near_stats);

  EXPECT_FALSE(near_stats.tile_count == 0);
  EXPECT_GE(near_stats.selected_level_max, far_stats.selected_level_max);
  EXPECT_GE(near_stats.selected_level_max, 14);
  EXPECT_LE(near_stats.selected_level_max, 20);

  globe::set_unmeshed_obb_height_pad(false, nullptr);
}

TEST(Globe, GpuDrawIdsUsesAncestorForHoles)
{
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id c0{2, 0, 0};
  const geo::Tile_id c1{2, 0, 1};
  const geo::Tile_id c2{2, 1, 0};
  const geo::Tile_id c3{2, 1, 1};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{p};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({c0, c1, c2, c3}, ready);
  ASSERT_EQ(draw.size(), 1u);
  EXPECT_EQ(draw[0], p);
}

TEST(Globe, GpuDrawIdsReadyChildrenOmitParent)
{
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id c0{2, 0, 0};
  const geo::Tile_id c1{2, 0, 1};
  const geo::Tile_id c2{2, 1, 0};
  const geo::Tile_id c3{2, 1, 1};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{p, c0, c1, c2, c3};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({c0, c1, c2, c3}, ready);
  ASSERT_EQ(draw.size(), 4u);
  for (const geo::Tile_id& id : draw)
    EXPECT_NE(id, p);
}

TEST(Globe, GpuDrawIdsPartialChildrenKeepParent)
{
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id c0{2, 0, 0};
  const geo::Tile_id c1{2, 0, 1};
  const geo::Tile_id c2{2, 1, 0};
  const geo::Tile_id c3{2, 1, 1};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{p, c0};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({c0, c1, c2, c3}, ready);
  ASSERT_EQ(draw.size(), 1u);
  EXPECT_EQ(draw[0], p);
}

TEST(Globe, GpuDrawIdsUsesDescendantsWhenParentMissing)
{
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id c0{2, 0, 0};
  const geo::Tile_id c1{2, 0, 1};
  const geo::Tile_id c2{2, 1, 0};
  const geo::Tile_id c3{2, 1, 1};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{c0, c1, c2, c3};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({p}, ready);
  ASSERT_EQ(draw.size(), 4u);
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> got(draw.begin(), draw.end());
  EXPECT_EQ(got.count(c0), 1u);
  EXPECT_EQ(got.count(c1), 1u);
  EXPECT_EQ(got.count(c2), 1u);
  EXPECT_EQ(got.count(c3), 1u);
}

TEST(Globe, GpuDrawIdsExactChildrenBeatFallbackParent)
{
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id c0{2, 0, 0};
  const geo::Tile_id c1{2, 0, 1};
  const geo::Tile_id c2{2, 1, 0};
  const geo::Tile_id c3{2, 1, 1};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{p, c0, c1, c2, c3};
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> exact{c0, c1, c2, c3};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({p}, ready, exact);
  ASSERT_EQ(draw.size(), 4u);
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> got(draw.begin(), draw.end());
  EXPECT_EQ(got.count(p), 0u);
  EXPECT_EQ(got.count(c0), 1u);
  EXPECT_EQ(got.count(c1), 1u);
  EXPECT_EQ(got.count(c2), 1u);
  EXPECT_EQ(got.count(c3), 1u);
}

TEST(Globe, GpuDrawIdsExactParentOmitsChildren)
{
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id c0{2, 0, 0};
  const geo::Tile_id c1{2, 0, 1};
  const geo::Tile_id c2{2, 1, 0};
  const geo::Tile_id c3{2, 1, 1};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{p, c0, c1, c2, c3};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({p}, ready, ready);
  ASSERT_EQ(draw.size(), 1u);
  EXPECT_EQ(draw[0], p);
}

TEST(Globe, GpuDrawIdsPrefersCoarserDescendant)
{
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id c0{2, 0, 0};
  const geo::Tile_id g00{3, 0, 0};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{c0, g00};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({p}, ready);
  ASSERT_EQ(draw.size(), 1u);
  EXPECT_EQ(draw[0], c0);
}

TEST(Globe, GpuDrawIdsPartialDescendantsKeepAncestor)
{
  const geo::Tile_id gp{0, 0, 0};
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id c0{2, 0, 0};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{gp, c0};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({p}, ready);
  ASSERT_EQ(draw.size(), 2u);
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> got(draw.begin(), draw.end());
  EXPECT_EQ(got.count(gp), 1u);
  EXPECT_EQ(got.count(c0), 1u);
}

TEST(Globe, GpuDrawIdsMixedZoomDescendantsCoverParent)
{
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id c1{2, 0, 1};
  const geo::Tile_id c2{2, 1, 0};
  const geo::Tile_id c3{2, 1, 1};
  const geo::Tile_id g00{3, 0, 0};
  const geo::Tile_id g01{3, 0, 1};
  const geo::Tile_id g10{3, 1, 0};
  const geo::Tile_id g11{3, 1, 1};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{p, c1, c2, c3, g00, g01, g10, g11};
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> exact{c1, c2, c3, g00, g01, g10, g11};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({p}, ready, exact);
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> got(draw.begin(), draw.end());
  EXPECT_EQ(got.count(p), 0u);
  EXPECT_EQ(got.count(c1), 1u);
  EXPECT_EQ(got.count(c2), 1u);
  EXPECT_EQ(got.count(c3), 1u);
  EXPECT_EQ(got.count(g00), 1u);
  EXPECT_EQ(got.count(g01), 1u);
  EXPECT_EQ(got.count(g10), 1u);
  EXPECT_EQ(got.count(g11), 1u);
}

TEST(Globe, GpuDrawIdsPartialExactChildrenKeepFallbackParent)
{
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id c0{2, 0, 0};
  const geo::Tile_id c1{2, 0, 1};
  const geo::Tile_id c2{2, 1, 0};
  const geo::Tile_id c3{2, 1, 1};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{p, c0};
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> exact{c0};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({p}, ready, exact);
  ASSERT_EQ(draw.size(), 2u);
  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> got(draw.begin(), draw.end());
  EXPECT_EQ(got.count(p), 1u);
  EXPECT_EQ(got.count(c0), 1u);
  EXPECT_EQ(got.count(c1), 0u);
  EXPECT_EQ(got.count(c2), 0u);
  EXPECT_EQ(got.count(c3), 0u);
}

TEST(Globe, GpuDrawIdsGrandchildrenWhenChildrenMissing)
{
  const geo::Tile_id p{1, 0, 0};
  const geo::Tile_id g00{3, 0, 0};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{g00};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({p}, ready);
  ASSERT_EQ(draw.size(), 1u);
  EXPECT_EQ(draw[0], g00);
}

TEST(Globe, GpuDrawIdsAncestorWhenNoDescendants)
{
  const geo::Tile_id gp{0, 0, 0};
  const geo::Tile_id p{1, 0, 0};

  std::unordered_set<geo::Tile_id, geo::Tile_id_hash> ready{gp};
  const std::vector<geo::Tile_id>                     draw = globe::gpu_draw_ids({p}, ready);
  ASSERT_EQ(draw.size(), 1u);
  EXPECT_EQ(draw[0], gp);
}

TEST(Globe, SelectTilesTiltedCloseUpDoesNotCollapseToOneTile)
{
  // Regression: a tilted close-up frustum-culled the z0 root (ENU OBB at lat 0 / lon 0), so
  // BFS visited one tile, the empty fallback left a single z18 postage stamp, and neighbors
  // never loaded until the camera moved.
  camera::Globe_camera cam;
  const double         lat = 40.0 * geo::c_deg_to_rad;
  const double         lon = -105.0 * geo::c_deg_to_rad;
  cam.set_view_lat_lon(lat, lon);
  cam.set_distance(geo::c_earth_radius + 500.0);

  const glm::dvec3 pivot = geo::geodetic_to_ecef(geo::Geodetic{lat, lon, 0.0});
  for (const double dy : {0.0, 80.0, 160.0, 240.0, 320.0})
  {
    camera::Globe_camera tilted = cam;
    tilted.begin_tilt_at(pivot);
    tilted.tilt_drag(0.0, dy, 720.0);
    tilted.end_tilt();

    globe::Tile_selector_stats      stats{};
    const std::vector<geo::Tile_id> tiles = globe::select_tiles(make_select_params_(tilted, 1280, 720), &stats);
    EXPECT_GT(tiles.size(), 1u) << "tilt dy=" << dy << " alt=" << tilted.range() << " tilt_deg=" << tilted.tilt_deg()
                                << " count=" << stats.tile_count << " visited=" << stats.tiles_visited;
    EXPECT_GE(stats.tile_count, 8) << "tilt dy=" << dy << " alt=" << tilted.range();
    EXPECT_GE(stats.tiles_visited, 8) << "tilt dy=" << dy;
  }
}

int tiles_in_front_(const camera::Globe_camera& cam, const std::vector<geo::Tile_id>& tiles)
{
  const glm::dvec3 eye   = cam.eye_ecef();
  const glm::dvec3 delta = cam.target_ecef() - eye;
  if (glm::dot(delta, delta) < 1e-12)
    return 0;

  const glm::dvec3 forward = glm::normalize(delta);
  int              n       = 0;
  for (const geo::Tile_id& id : tiles)
  {
    double box_min_z = 0.0;
    double box_max_z = 0.0;
    globe::tile_obb_view_depth_range(globe::make_tile_obb(id), eye, forward, box_min_z, box_max_z);
    if (box_max_z > 0.0)
      ++n;
  }
  return n;
}

TEST(Globe, SelectTilesTiltedOrbitHasNoSiblingHoles)
{
  // Regression: at ~715 km with ~43 deg tilt, frustum NDC samples dropped on-screen children
  // while siblings stayed, so tiles popped in/out and the globe looked like Swiss cheese.
  camera::Globe_camera cam;
  const double         lat = 28.6686 * geo::c_deg_to_rad;
  const double         lon = -100.4566 * geo::c_deg_to_rad;
  cam.set_view_lat_lon(lat, lon);
  cam.set_distance(geo::c_earth_radius + 715603.0);

  const glm::dvec3 pivot = geo::geodetic_to_ecef(geo::Geodetic{lat, lon, 0.0});
  cam.begin_tilt_at(pivot);
  cam.tilt_drag(0.0, 170.0, 720.0);
  cam.end_tilt();

  globe::Tile_select_params params = make_select_params_(cam, 1280, 720);
  params.max_tiles                 = 1024;
  globe::Tile_selector_stats stats{};
  const std::vector<geo::Tile_id> tiles = globe::select_tiles(params, &stats);
  EXPECT_GE(tiles.size(), 16u) << "tilt_deg=" << cam.tilt_deg() << " alt=" << cam.range()
                               << " count=" << stats.tile_count;
  expect_no_on_screen_sibling_holes_(cam, tiles);
}

TEST(Globe, SelectedTilesSurviveNearFar)
{
  struct Pose
  {
    const char* name;
    double      lat_deg;
    double      lon_deg;
    double      alt_m;
    double      tilt_dy;
  };
  const Pose poses[] = {
      {"default-ish", 20.0, -30.0, geo::c_earth_radius * 1.5, 0.0},
      {"orbit-tilt", 28.6686, -100.4566, 715603.0, 170.0},
      {"close-up", 40.0, -105.0, 500.0, 0.0},
      {"close-tilt", 40.0, -105.0, 500.0, 240.0},
      {"mountain-low", 39.0, -106.0, 50.0, 80.0},
  };

  globe::set_unmeshed_obb_height_pad(true, nullptr);
  for (const Pose& p : poses)
  {
    camera::Globe_camera cam;
    const double         lat = p.lat_deg * geo::c_deg_to_rad;
    const double         lon = p.lon_deg * geo::c_deg_to_rad;
    cam.set_view_lat_lon(lat, lon);
    cam.set_distance(geo::c_earth_radius + p.alt_m);
    if (p.tilt_dy > 0.0)
    {
      cam.begin_tilt_at(geo::geodetic_to_ecef(geo::Geodetic{lat, lon, 0.0}));
      cam.tilt_drag(0.0, p.tilt_dy, 720.0);
      cam.end_tilt();
    }

    globe::Tile_select_params params = make_select_params_(cam, 1280, 720);
    params.max_tiles                 = 1024;
    const std::vector<geo::Tile_id> tiles    = globe::select_tiles(params, nullptr);
    const int                       in_front = tiles_in_front_(cam, tiles);
    EXPECT_FALSE(tiles.empty()) << p.name;
    EXPECT_GT(in_front, 0) << p.name << " tiles=" << tiles.size() << " alt=" << cam.range()
                           << " tilt=" << cam.tilt_deg();
  }
  globe::set_unmeshed_obb_height_pad(false, nullptr);
}

TEST(Globe, LodMultiplierIncreasesRefinement)
{
  camera::Globe_camera cam;
  cam.set_view_lat_lon(40.0 * geo::c_deg_to_rad, -105.0 * geo::c_deg_to_rad);
  cam.set_distance(geo::c_earth_radius + 5.0e4);

  globe::Tile_select_params lo = make_select_params_(cam, 1280, 720);
  lo.lod_multiplier            = 0.5;
  globe::Tile_select_params hi = make_select_params_(cam, 1280, 720);
  hi.lod_multiplier            = 2.0;

  globe::Tile_selector_stats lo_stats{};
  globe::Tile_selector_stats hi_stats{};
  globe::select_tiles(lo, &lo_stats);
  globe::select_tiles(hi, &hi_stats);

  EXPECT_GE(hi_stats.selected_level_max, lo_stats.selected_level_max);
  EXPECT_GE(hi_stats.tile_count, lo_stats.tile_count);
}

TEST(Tiles, DownloadConcurrencyConfig)
{
  EXPECT_GE(tiles::c_default_concurrent_tile_downloads, tiles::c_min_concurrent_tile_downloads);
  EXPECT_LE(tiles::c_default_concurrent_tile_downloads, tiles::c_max_concurrent_tile_downloads);

  tiles::Http_client http;
  EXPECT_EQ(http.max_concurrent_downloads(), tiles::c_default_concurrent_tile_downloads);

  http.set_max_concurrent_downloads(2);
  EXPECT_EQ(http.max_concurrent_downloads(), 2u);

  http.set_max_concurrent_downloads(0);
  EXPECT_EQ(http.max_concurrent_downloads(), tiles::c_min_concurrent_tile_downloads);

  http.set_max_concurrent_downloads(tiles::c_max_concurrent_tile_downloads + 1);
  EXPECT_EQ(http.max_concurrent_downloads(), tiles::c_max_concurrent_tile_downloads);

  http.shutdown();
}

TEST(Tiles, ExpandTileUrl)
{
  EXPECT_EQ(tiles::expand_tile_url("https://x/{z}/{x}/{y}.png", 5, 3, 9), "https://x/5/3/9.png");
  EXPECT_EQ(tiles::expand_tile_url("https://x/tile/{z}/{y}/{x}", 5, 3, 9), "https://x/tile/5/9/3");
}

TEST(Tiles, NoDataImageryDetectsEsriPlaceholder)
{
  EXPECT_FALSE(tiles::is_no_data_imagery(nullptr, 0));
  EXPECT_FALSE(tiles::is_no_data_imagery(nullptr, 10));

  const std::uint8_t garbage[] = {0xff, 0xd8, 0xff, 0x00, 0x11, 0x22};
  EXPECT_FALSE(tiles::is_no_data_imagery(garbage, sizeof(garbage)));

  // 1x1 red PNG -- real imagery, not the Esri gray placeholder.
  const std::uint8_t red_png[] = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
                                  0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x02, 0x00, 0x00,
                                  0x00, 0x90, 0x77, 0x53, 0xde, 0x00, 0x00, 0x00, 0x0c, 0x49, 0x44, 0x41, 0x54, 0x78,
                                  0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0x00, 0x00, 0x03, 0x01, 0x01, 0x00, 0xc9, 0xfe, 0x92,
                                  0xef, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
  EXPECT_FALSE(tiles::is_no_data_imagery(red_png, sizeof(red_png)));

  const auto    path = std::filesystem::path(__FILE__).parent_path() / "data" / "esri_no_data.jpg";
  std::ifstream in(path, std::ios::binary);
  ASSERT_TRUE(in.good()) << path.string();
  const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  EXPECT_EQ(bytes.size(), 2521u);
  EXPECT_TRUE(tiles::is_no_data_imagery(bytes.data(), bytes.size()));
}

TEST(Tiles, LoadBasemapConfigParsesCatalog)
{
  const char*   path = "test_basemaps.json";
  std::ofstream file(path);
  file << R"({
    "basemaps": [
      {"id": "a", "name": "A", "url_template": "https://a/{z}/{x}/{y}.png",
       "attribution": "Attr A", "attribution_url": "https://a/", "max_z": 12},
      {"id": "b", "name": "B", "url_template": "https://b/{z}/{y}/{x}"}
    ]
  })";
  file.close();

  std::vector<tiles::Basemap_def> catalog;
  std::string                     error;
  ASSERT_TRUE(tiles::load_basemap_config(path, catalog, error)) << error;
  ASSERT_EQ(catalog.size(), 2u);
  EXPECT_EQ(catalog[0].id, "a");
  EXPECT_EQ(catalog[0].name, "A");
  EXPECT_EQ(catalog[0].max_z, 12);
  EXPECT_EQ(catalog[0].attribution, "Attr A");
  EXPECT_EQ(catalog[1].id, "b");
  EXPECT_EQ(catalog[1].max_z, 19); // default when omitted

  std::remove(path);
}

TEST(Tiles, LoadBasemapConfigMissingFileFails)
{
  std::vector<tiles::Basemap_def> catalog;
  std::string                     error;
  EXPECT_FALSE(tiles::load_basemap_config("does_not_exist.json", catalog, error));
  EXPECT_TRUE(catalog.empty());
}

TEST(Tiles, CachePinSurvivesEvict)
{
  tiles::Http_client http;
  tiles::Tile_cache  cache(http, 2, ":memory:");

  const tiles::Tile_key a{tiles::Tile_layer::Elevation, {1, 0, 0}};
  const tiles::Tile_key b{tiles::Tile_layer::Elevation, {1, 0, 1}};
  const tiles::Tile_key c{tiles::Tile_layer::Elevation, {1, 1, 0}};
  const tiles::Tile_key d{tiles::Tile_layer::Elevation, {1, 1, 1}};

  cache.request(a);
  cache.request(b);
  cache.pin(a);
  cache.pin(a);
  EXPECT_EQ(cache.pin_count(a), 2);
  cache.unpin(a);
  EXPECT_EQ(cache.pin_count(a), 1);

  cache.poll();
  cache.request(c);
  EXPECT_TRUE(cache.contains(a));
  EXPECT_TRUE(cache.contains(c));
  EXPECT_FALSE(cache.contains(b));
  EXPECT_EQ(cache.entry_count(), 2u);

  cache.unpin(a);
  EXPECT_EQ(cache.pin_count(a), 0);
  cache.poll();
  cache.request(d);
  EXPECT_FALSE(cache.contains(a));

  http.shutdown();
}

TEST(Tiles, StorePutGetRoundtrip)
{
  tiles::Tile_store               store(":memory:");
  const std::string               url = "https://example.invalid/tile/1/2/3";
  const std::vector<std::uint8_t> body{0x4a, 0x46, 0x49, 0x46, 0x00, 0x01, 0x02};

  store.put(url, body);

  bool                      done = false;
  bool                      hit  = false;
  std::vector<std::uint8_t> got;
  store.get(url,
            [&](tiles::Tile_store_result r)
            {
              done = true;
              hit  = r.hit;
              got  = std::move(r.body);
            });

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!done && std::chrono::steady_clock::now() < deadline)
  {
    store.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  EXPECT_TRUE(done);
  EXPECT_TRUE(hit);
  EXPECT_EQ(got, body);
  store.shutdown();
}

TEST(Tiles, StoreClearDropsBodies)
{
  tiles::Tile_store               store(":memory:");
  const std::string               url = "https://example.invalid/tile/clear/1";
  const std::vector<std::uint8_t> body{0x11, 0x22, 0x33};

  store.put(url, body);

  const auto put_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (store.stats().entries < 1 && std::chrono::steady_clock::now() < put_deadline)
  {
    store.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  EXPECT_GE(store.stats().entries, 1);

  store.clear();

  const auto clear_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (store.stats().entries != 0 && std::chrono::steady_clock::now() < clear_deadline)
  {
    store.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  EXPECT_EQ(store.stats().entries, 0);

  bool done = false;
  bool hit  = false;
  store.get(url,
            [&](tiles::Tile_store_result r)
            {
              done = true;
              hit  = r.hit;
            });

  const auto get_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!done && std::chrono::steady_clock::now() < get_deadline)
  {
    store.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  EXPECT_TRUE(done);
  EXPECT_FALSE(hit);
  store.shutdown();
}

TEST(Tiles, StoreCancelThenGet)
{
  tiles::Tile_store               store(":memory:");
  const std::string               url = "https://example.invalid/tile/cancel/1";
  const std::vector<std::uint8_t> body{0x01, 0x02, 0x03};

  bool                first_done = false;
  std::string         first_err;
  const std::uint64_t id = store.get(url,
                                     [&](tiles::Tile_store_result r)
                                     {
                                       first_done = true;
                                       first_err  = r.error;
                                     });
  store.cancel(id);

  const auto cancel_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!first_done && std::chrono::steady_clock::now() < cancel_deadline)
  {
    store.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  EXPECT_TRUE(first_done);
  EXPECT_EQ(first_err, "cancelled");

  store.put(url, body);

  bool                      done = false;
  bool                      hit  = false;
  std::vector<std::uint8_t> got;
  store.get(url,
            [&](tiles::Tile_store_result r)
            {
              done = true;
              hit  = r.hit;
              got  = std::move(r.body);
            });

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!done && std::chrono::steady_clock::now() < deadline)
  {
    store.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  EXPECT_TRUE(done);
  EXPECT_TRUE(hit);
  EXPECT_EQ(got, body);
  store.shutdown();
}

TEST(Tiles, StoreGetNotStarvedByPuts)
{
  tiles::Tile_store               store(":memory:");
  const std::string               url = "https://example.invalid/tile/keep/1";
  const std::vector<std::uint8_t> body{0x11, 0x22, 0x33};

  store.put(url, body);

  const auto put_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (store.stats().entries < 1 && std::chrono::steady_clock::now() < put_deadline)
  {
    store.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  ASSERT_GE(store.stats().entries, 1);

  const std::vector<std::uint8_t> filler(4096, 0x7e);
  for (int i = 0; i < 80; ++i)
    store.put("https://example.invalid/tile/fill/" + std::to_string(i), filler);

  bool                      done = false;
  bool                      hit  = false;
  std::vector<std::uint8_t> got;
  store.get(url,
            [&](tiles::Tile_store_result r)
            {
              done = true;
              hit  = r.hit;
              got  = std::move(r.body);
            });

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!done && std::chrono::steady_clock::now() < deadline)
  {
    store.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  EXPECT_TRUE(done);
  EXPECT_TRUE(hit);
  EXPECT_EQ(got, body);
  store.shutdown();
}

TEST(Tiles, StoreGbAndMaxBytes)
{
  EXPECT_EQ(tiles::tile_store_gb_to_bytes(2.0), tiles::c_tile_store_max_bytes);
  EXPECT_NEAR(tiles::tile_store_bytes_to_gb(tiles::c_tile_store_max_bytes), 2.0, 1e-12);
  EXPECT_EQ(tiles::tile_store_gb_to_bytes(0.0), tiles::c_tile_store_ui_min_bytes);
  EXPECT_EQ(tiles::tile_store_gb_to_bytes(1000.0), tiles::c_tile_store_cap_bytes);

  tiles::Tile_store store(":memory:");
  EXPECT_EQ(store.max_bytes(), tiles::c_tile_store_max_bytes);

  store.set_max_bytes(0);
  EXPECT_EQ(store.max_bytes(), tiles::c_tile_store_min_bytes);

  store.set_max_bytes(~0ull);
  EXPECT_EQ(store.max_bytes(), tiles::c_tile_store_cap_bytes);

  store.set_max_bytes(10000);
  const std::vector<std::uint8_t> body(2000, 0x5a);
  for (int i = 0; i < 3; ++i)
    store.put("https://example.invalid/tile/sz/" + std::to_string(i), body);

  const auto fill_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (store.stats().entries < 3 && std::chrono::steady_clock::now() < fill_deadline)
  {
    store.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  ASSERT_EQ(store.stats().entries, 3);

  store.set_max_bytes(2500);
  const auto shrink_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (store.stats().bytes > 2500ull && std::chrono::steady_clock::now() < shrink_deadline)
  {
    store.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  EXPECT_LE(store.stats().bytes, 2500ull);
  EXPECT_EQ(store.stats().entries, 1);
  store.shutdown();
}

TEST(Tiles, ElevationUrlAndMaxZ)
{
  EXPECT_EQ(tiles::c_elevation_max_z, 16);
  EXPECT_EQ(tiles::Tile_cache::elevation_url({3, 5, 6}),
            "https://elevation3d.arcgis.com/arcgis/rest/services/WorldElevation3D/Terrain3D/ImageServer/tile/3/5/6");
}

TEST(Tiles, ElevationRequestIdFollowsTileLod)
{
  const geo::Tile_id id{14, 100, 200};

  const geo::Tile_id same = tiles::elevation_request_id(id, 1.0f);
  EXPECT_EQ(same.z, 14);
  EXPECT_EQ(same.x, 200);
  EXPECT_EQ(same.y, 100);

  const geo::Tile_id one = tiles::elevation_request_id(id, 0.5f);
  EXPECT_EQ(one, geo::parent_tile(id));

  const geo::Tile_id two = tiles::elevation_request_id(id, 0.25f);
  EXPECT_EQ(two, geo::parent_tile(geo::parent_tile(id)));

  // Finer than the imagery tile is clamped to the tile (after the service max-z cap).
  const geo::Tile_id finer = tiles::elevation_request_id(id, 4.0f);
  EXPECT_EQ(finer, same);

  const geo::Tile_id high{18, 40, 80};
  const geo::Tile_id capped = tiles::elevation_request_id(high, 1.0f);
  EXPECT_EQ(capped.z, tiles::c_elevation_max_z);
  EXPECT_EQ(capped, geo::parent_tile(geo::parent_tile(high)));

  const geo::Tile_id high_coarse = tiles::elevation_request_id(high, 0.5f);
  EXPECT_EQ(high_coarse, geo::parent_tile(capped));
}

TEST(Tiles, ElevationMeshResFollowsZoomGap)
{
  const geo::Tile_id img{14, 100, 200};
  EXPECT_EQ(tiles::elevation_mesh_res(img, img), tiles::c_elevation_mesh_res_at_match);
  EXPECT_EQ(tiles::elevation_mesh_res(img, geo::parent_tile(img)), tiles::c_elevation_mesh_res_at_match / 2);
  EXPECT_EQ(tiles::elevation_mesh_res(img, geo::parent_tile(geo::parent_tile(img))), tiles::c_elevation_mesh_res_at_match / 4);

  const geo::Tile_id elev = tiles::elevation_request_id(img, 0.5f);
  EXPECT_EQ(tiles::elevation_mesh_res(img, elev), tiles::c_elevation_mesh_res_at_match / 2);

  // Many dropped levels still stop at the minimum tessellation.
  EXPECT_EQ(tiles::elevation_mesh_res({16, 0, 0}, {0, 0, 0}), tiles::c_elevation_mesh_res_min);
}

TEST(Tiles, MeshTerrainSeaLevelVsConstantHeight)
{
  const geo::Tile_id id{2, 1, 1};

  const tiles::Mesh_terrain sea = tiles::build_mesh_terrain(id, nullptr, 4);
  ASSERT_FALSE(sea.vertices.empty());
  for (const tiles::Mesh_terrain_vertex& vtx : sea.vertices)
  {
    const glm::dvec3 p(sea.origin_x + vtx.px, sea.origin_y + vtx.py, sea.origin_z + vtx.pz);
    EXPECT_NEAR(glm::length(p), geo::c_earth_radius, 1.0);
  }

  tiles::Elevation_tile elev;
  elev.width                     = 2;
  elev.height                    = 2;
  elev.heights_m                 = {500.0f, 500.0f, 500.0f, 500.0f};
  const tiles::Mesh_terrain high = tiles::build_mesh_terrain(id, &elev, 4);
  ASSERT_EQ(high.vertices.size(), sea.vertices.size());
  for (const tiles::Mesh_terrain_vertex& vtx : high.vertices)
  {
    const glm::dvec3 p(high.origin_x + vtx.px, high.origin_y + vtx.py, high.origin_z + vtx.pz);
    EXPECT_NEAR(glm::length(p), geo::c_earth_radius + 500.0, 1.0);
  }

  const glm::dvec3 n      = glm::normalize(glm::dvec3(high.origin_x, high.origin_y, high.origin_z));
  const glm::dvec3 o      = n * (geo::c_earth_radius + 2.0e5);
  const glm::dvec3 d      = -n;
  double           t_sea  = 0.0;
  double           t_high = 0.0;
  ASSERT_TRUE(tiles::ray_hit_mesh_terrain(sea, o, d, t_sea));
  ASSERT_TRUE(tiles::ray_hit_mesh_terrain(high, o, d, t_high));
  EXPECT_LT(t_high, t_sea);
}

TEST(Tiles, MeshLineIndices)
{
  const tiles::Mesh_terrain mesh = tiles::build_mesh_terrain({2, 1, 1}, nullptr, 4);
  // 5 rows of 4 horizontal edges + 5 cols of 4 vertical edges, 2 indices each.
  EXPECT_EQ(mesh.line_indices.size(), 80u);
}

TEST(Tiles, MeshTerrainElevationUvRemap)
{
  tiles::Elevation_tile elev;
  elev.width     = 2;
  elev.height    = 2;
  elev.heights_m = {0.0f, 0.0f, 0.0f, 2000.0f}; // SE cell

  const geo::Tile_id      id{1, 0, 0};
  const geo::Tile_uv_rect nw_only{0.0, 0.0, 0.0};
  const geo::Tile_uv_rect se_only{1.0, 1.0, 0.0};

  const tiles::Mesh_terrain nw = tiles::build_mesh_terrain(id, &elev, 2, nw_only);
  const tiles::Mesh_terrain se = tiles::build_mesh_terrain(id, &elev, 2, se_only);
  ASSERT_FALSE(nw.vertices.empty());
  ASSERT_EQ(nw.vertices.size(), se.vertices.size());

  for (const tiles::Mesh_terrain_vertex& vtx : nw.vertices)
  {
    const glm::dvec3 p(nw.origin_x + vtx.px, nw.origin_y + vtx.py, nw.origin_z + vtx.pz);
    EXPECT_NEAR(glm::length(p), geo::c_earth_radius, 1.0);
  }
  for (const tiles::Mesh_terrain_vertex& vtx : se.vertices)
  {
    const glm::dvec3 p(se.origin_x + vtx.px, se.origin_y + vtx.py, se.origin_z + vtx.pz);
    EXPECT_NEAR(glm::length(p), geo::c_earth_radius + 2000.0, 1.0);
  }
}

TEST(Tiles, TileContactEdgeCornerAndParent)
{
  const tiles::Tile_contact east = tiles::tile_contact({1, 0, 0}, {1, 0, 1});
  EXPECT_TRUE(east.valid);
  EXPECT_FALSE(east.corner);
  EXPECT_EQ(east.a_side, tiles::Tile_side::East);
  EXPECT_EQ(east.b_side, tiles::Tile_side::West);
  EXPECT_NEAR(east.a_t0, 0.0, 1e-12);
  EXPECT_NEAR(east.a_t1, 1.0, 1e-12);

  const tiles::Tile_contact south = tiles::tile_contact({1, 0, 0}, {1, 1, 0});
  EXPECT_TRUE(south.valid);
  EXPECT_FALSE(south.corner);
  EXPECT_EQ(south.a_side, tiles::Tile_side::South);
  EXPECT_EQ(south.b_side, tiles::Tile_side::North);

  const tiles::Tile_contact se = tiles::tile_contact({1, 0, 0}, {1, 1, 1});
  EXPECT_TRUE(se.valid);
  EXPECT_TRUE(se.corner);

  const tiles::Tile_contact self = tiles::tile_contact({2, 0, 0}, {2, 0, 0});
  EXPECT_FALSE(self.valid);

  const tiles::Tile_contact parent_child = tiles::tile_contact({2, 0, 0}, {1, 0, 0});
  EXPECT_FALSE(parent_child.valid);

  // Child (2,0,1) is the west neighbor of parent (1,0,1) covering the east half of (1,0,0)'s sibling.
  const tiles::Tile_contact child_parent = tiles::tile_contact({2, 0, 1}, {1, 0, 1});
  EXPECT_TRUE(child_parent.valid);
  EXPECT_FALSE(child_parent.corner);
  EXPECT_EQ(child_parent.a_side, tiles::Tile_side::East);
  EXPECT_EQ(child_parent.b_side, tiles::Tile_side::West);
  EXPECT_NEAR(child_parent.a_t0, 0.0, 1e-12);
  EXPECT_NEAR(child_parent.a_t1, 1.0, 1e-12);
  EXPECT_NEAR(child_parent.b_t0, 0.0, 1e-12);
  EXPECT_NEAR(child_parent.b_t1, 0.5, 1e-12);

  const tiles::Tile_contact wrap = tiles::tile_contact({1, 0, 1}, {1, 0, 0});
  EXPECT_TRUE(wrap.valid);
  EXPECT_EQ(wrap.a_side, tiles::Tile_side::East);
}

TEST(Tiles, MeshTerrainSmoothNormals)
{
  const geo::Tile_id west_id{2, 1, 1};
  const geo::Tile_id east_id{2, 1, 2};
  const int          res = 4;

  tiles::Mesh_terrain west = tiles::build_mesh_terrain(west_id, nullptr, res);
  tiles::Mesh_terrain east = tiles::build_mesh_terrain(east_id, nullptr, res);
  ASSERT_EQ(west.vertices.size(), static_cast<std::size_t>((res + 1) * (res + 1)));

  const int        mid = res / 2;
  const int        wv  = mid * (res + 1) + res;
  const glm::dvec3 wpos(west.origin_x + west.vertices[wv].px, west.origin_y + west.vertices[wv].py,
                        west.origin_z + west.vertices[wv].pz);
  const glm::dvec3 wn(west.vertices[wv].nx, west.vertices[wv].ny, west.vertices[wv].nz);
  EXPECT_GT(glm::dot(glm::normalize(wn), glm::normalize(wpos)), 0.95);

  const tiles::Mesh_terrain* nbrs[]  = {&east};
  tiles::Mesh_terrain        west_st = west;
  tiles::apply_smooth_normals(west_st, nbrs, 1);
  const tiles::Mesh_terrain* wptr[] = {&west_st};
  tiles::apply_smooth_normals(east, wptr, 1);

  const int        ev = mid * (res + 1);
  const glm::dvec3 wsn(west_st.vertices[wv].nx, west_st.vertices[wv].ny, west_st.vertices[wv].nz);
  const glm::dvec3 esn(east.vertices[ev].nx, east.vertices[ev].ny, east.vertices[ev].nz);
  EXPECT_NEAR(glm::dot(glm::normalize(wsn), glm::normalize(esn)), 1.0, 1e-4);
}

TEST(Tiles, MeshTerrainSmoothNormalsFollowNeighbors)
{
  // Ridge along the shared edge: stitching in the neighbor must change the seam normal.
  tiles::Elevation_tile west_e;
  west_e.width     = 3;
  west_e.height    = 3;
  west_e.heights_m = {0.f, 50.f, 200.f, 0.f, 50.f, 200.f, 0.f, 50.f, 200.f};
  tiles::Elevation_tile east_e;
  east_e.width     = 3;
  east_e.height    = 3;
  east_e.heights_m = {200.f, 50.f, 0.f, 200.f, 50.f, 0.f, 200.f, 50.f, 0.f};

  const geo::Tile_id  west_id{3, 2, 4};
  const geo::Tile_id  east_id{3, 2, 5};
  tiles::Mesh_terrain west = tiles::build_mesh_terrain(west_id, &west_e, 2);
  tiles::Mesh_terrain east = tiles::build_mesh_terrain(east_id, &east_e, 2);

  const int                  wv = 1 * 3 + 2;
  const glm::dvec3           isolated(west.vertices[wv].nx, west.vertices[wv].ny, west.vertices[wv].nz);
  const tiles::Mesh_terrain* nbrs[] = {&east};
  tiles::apply_smooth_normals(west, nbrs, 1);
  const glm::dvec3 stitched(west.vertices[wv].nx, west.vertices[wv].ny, west.vertices[wv].nz);
  EXPECT_LT(glm::dot(glm::normalize(isolated), glm::normalize(stitched)), 0.999);

  tiles::Mesh_terrain       child  = tiles::build_mesh_terrain({4, 4, 11}, nullptr, 4);
  tiles::Mesh_terrain       parent = tiles::build_mesh_terrain({3, 2, 6}, nullptr, 4);
  const tiles::Tile_contact c      = tiles::tile_contact(child.tile_id, parent.tile_id);
  ASSERT_TRUE(c.valid);
  const tiles::Mesh_terrain* pnbrs[] = {&parent};
  tiles::apply_smooth_normals(child, pnbrs, 1);
  const glm::dvec3 after(child.vertices.back().nx, child.vertices.back().ny, child.vertices.back().nz);
  EXPECT_GT(glm::length(after), 0.5);
}

TEST(Tiles, JobCpuCompletesOnPoll)
{
  tiles::Job_cpu   jobs(2);
  std::atomic<int> work_n{0};
  int              done_n = 0;
  jobs.submit([&]() { work_n.store(7); }, [&]() { done_n = work_n.load(); });

  for (int i = 0; i < 200 && done_n == 0; ++i)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    jobs.poll();
  }
  EXPECT_EQ(done_n, 7);
}

TEST(Camera, PathInterpolatesAndRoundtrips)
{
  camera::Globe_camera a;
  a.set_pose(glm::dvec3(geo::c_earth_radius * 2.0, 0.0, 0.0), glm::dvec3(0.0), glm::dvec3(0.0, 0.0, 1.0));
  camera::Globe_camera b;
  b.set_pose(glm::dvec3(0.0, geo::c_earth_radius * 2.0, 0.0), glm::dvec3(0.0), glm::dvec3(0.0, 0.0, 1.0));

  camera::Camera_path path;
  path.set_interval_s(0.2);
  path.start_record(0.0, a);
  path.tick_record(0.2, b);
  path.stop_record();
  ASSERT_EQ(path.sample_count(), 2);
  EXPECT_NEAR(path.duration_s(), 0.2, 1e-12);

  glm::dvec3 eye, target, up;
  ASSERT_TRUE(path.sample_at(0.1, eye, target, up));
  EXPECT_NEAR(glm::length(eye), geo::c_earth_radius * 2.0, 1.0);
  EXPECT_NEAR(eye.x, eye.y, 1.0);
  EXPECT_GT(eye.x, 0.0);

  std::string text;
  ASSERT_TRUE(path.to_text(text));
  camera::Camera_path loaded;
  std::string         err;
  ASSERT_TRUE(loaded.from_text(text, err)) << err;
  EXPECT_EQ(loaded.sample_count(), 2);
  EXPECT_NEAR(loaded.interval_s(), 0.2, 1e-9);

  const std::filesystem::path tmp = std::filesystem::temp_directory_path() / "flightsim_camera_path_test.txt";
  ASSERT_TRUE(path.save_file(tmp.string(), err)) << err;
  camera::Camera_path from_file;
  ASSERT_TRUE(from_file.load_file(tmp.string(), err)) << err;
  EXPECT_EQ(from_file.sample_count(), 2);
  std::filesystem::remove(tmp);

  path.set_interval_s(0.01);
  EXPECT_NEAR(path.interval_s(), camera::c_min_camera_path_interval_s, 1e-12);
  path.set_interval_s(9.0);
  EXPECT_NEAR(path.interval_s(), camera::c_max_camera_path_interval_s, 1e-12);
}

TEST(Camera, FpvLookAndTranslate)
{
  camera::Globe_camera cam;
  const glm::dvec3     eye0(geo::c_earth_radius * 2.0, 0.0, 0.0);
  cam.set_pose(eye0, glm::dvec3(0.0), glm::dvec3(0.0, 0.0, 1.0));
  const glm::dvec3 t0 = cam.target_ecef();
  cam.look_fpv(0.25, 0.0);
  EXPECT_LT(glm::length(cam.eye_ecef() - eye0), 1e-6);
  EXPECT_GT(glm::length(cam.target_ecef() - t0), 1.0);

  const glm::dvec3 e1   = cam.eye_ecef();
  const glm::dvec3 look = glm::normalize(cam.target_ecef() - e1);
  cam.translate_fpv(1000.0, 0.0, 0.0);
  const glm::dvec3 de = cam.eye_ecef() - e1;
  EXPECT_NEAR(glm::length(de), 1000.0, 1e-3);
  EXPECT_GT(glm::dot(glm::normalize(de), look), 0.99);
}

TEST(Camera, TiltShiftRotatesAboutEyeToPick)
{
  camera::Globe_camera cam;
  const glm::dvec3     eye0(geo::c_earth_radius * 2.0, 0.0, 0.0);
  cam.set_pose(eye0, glm::dvec3(0.0), glm::dvec3(0.0, 0.0, 1.0));
  const glm::dvec3 pivot(geo::c_earth_radius, 0.0, 0.0);
  ASSERT_TRUE(cam.begin_tilt_at(pivot));
  const glm::dvec3 u0 = cam.up_ecef();
  cam.tilt_drag(80.0, 0.0, 720.0, true);
  EXPECT_LT(glm::length(cam.eye_ecef() - eye0), 1e-6);
  EXPECT_GT(glm::length(cam.up_ecef() - u0), 1e-3);
  EXPECT_NEAR(glm::dot(glm::normalize(pivot - cam.eye_ecef()), glm::normalize(pivot - eye0)), 1.0, 1e-9);
}

TEST(Tiles, ManifestRoundtripAndRequestLog)
{
  tiles::Tile_manifest man;
  man.urls = {"https://example.invalid/a", "https://example.invalid/b", "https://example.invalid/a"};
  std::string text;
  ASSERT_TRUE(man.to_text(text));
  EXPECT_NE(text.find("flightsim-tile-manifest 1"), std::string::npos);

  tiles::Tile_manifest loaded;
  std::string          err;
  ASSERT_TRUE(loaded.from_text(text, err)) << err;
  ASSERT_EQ(loaded.urls.size(), 2u);
  EXPECT_EQ(loaded.urls[0], "https://example.invalid/a");
  EXPECT_EQ(loaded.urls[1], "https://example.invalid/b");

  tiles::Tile_manifest from_comments;
  ASSERT_TRUE(from_comments.from_text("flightsim-tile-manifest 1\n# skip\nhttps://example.invalid/c\n", err)) << err;
  ASSERT_EQ(from_comments.urls.size(), 1u);

  tiles::Tile_manifest bad;
  EXPECT_FALSE(bad.from_text("not-a-manifest\n", err));

  const std::filesystem::path tmp = std::filesystem::temp_directory_path() / "flightsim_tile_manifest_test.txt";
  ASSERT_TRUE(man.save_file(tmp.string(), err)) << err;
  tiles::Tile_manifest from_file;
  ASSERT_TRUE(from_file.load_file(tmp.string(), err)) << err;
  EXPECT_EQ(from_file.urls.size(), 2u);
  std::filesystem::remove(tmp);

  tiles::Http_client http;
  tiles::Tile_cache  cache(http, 8, ":memory:");
  cache.begin_request_log();
  const geo::Tile_id id{3, 5, 6};
  cache.request(tiles::Tile_key{tiles::Tile_layer::Elevation, id});
  cache.request(tiles::Tile_key{tiles::Tile_layer::Elevation, id});
  ASSERT_EQ(cache.request_log().size(), 1u);
  EXPECT_EQ(cache.request_log()[0], tiles::Tile_cache::elevation_url(id));
  cache.end_request_log();
  EXPECT_FALSE(cache.request_log_enabled());
  http.shutdown();
}

TEST(Tiles, CachePrefsRoundtripAndClamp)
{
  tiles::Cache_prefs p;
  p.totals      = false;
  p.hide_ram    = false;
  p.disk        = false;
  p.disk_bytes  = tiles::tile_store_gb_to_bytes(1.5);
  p.workers     = 12;
  p.gpu_uploads = 24;

  std::string text;
  ASSERT_TRUE(tiles::cache_prefs_to_text(p, text));
  EXPECT_NE(text.find("flightsim-cache-prefs 1"), std::string::npos);

  tiles::Cache_prefs loaded;
  std::string        err;
  ASSERT_TRUE(tiles::cache_prefs_from_text(text, loaded, err)) << err;
  EXPECT_FALSE(loaded.totals);
  EXPECT_FALSE(loaded.hide_ram);
  EXPECT_FALSE(loaded.disk);
  EXPECT_EQ(loaded.workers, 12u);
  EXPECT_EQ(loaded.gpu_uploads, 24);
  EXPECT_NEAR(tiles::tile_store_bytes_to_gb(loaded.disk_bytes), 1.5, 1e-6);

  tiles::Cache_prefs clamped;
  ASSERT_TRUE(
      tiles::cache_prefs_from_text("flightsim-cache-prefs 1\nworkers 99\ngpu_uploads 0\n# skip\nhide_ram 0\n", clamped, err))
      << err;
  EXPECT_EQ(clamped.workers, tiles::c_max_concurrent_tile_downloads);
  EXPECT_EQ(clamped.gpu_uploads, globe::c_min_gpu_uploads_per_frame);
  EXPECT_FALSE(clamped.hide_ram);
  EXPECT_TRUE(clamped.totals);

  tiles::Cache_prefs bad;
  EXPECT_FALSE(tiles::cache_prefs_from_text("not-prefs\n", bad, err));
}

TEST(Hist, RgbCurvesIdentityBake)
{
  hist::Rgb_curves curves;
  EXPECT_TRUE(curves.is_identity());

  std::uint8_t lut[hist::c_hist_bins][4];
  curves.bake(lut);
  for (int i = 0; i < hist::c_hist_bins; ++i)
  {
    EXPECT_EQ(lut[i][0], i);
    EXPECT_EQ(lut[i][1], i);
    EXPECT_EQ(lut[i][2], i);
    EXPECT_EQ(lut[i][3], 255);
  }
}

TEST(Hist, RgbCurvesInteriorPointBake)
{
  hist::Rgb_curves curves;
  const int        idx = curves.add_point(0, 0.5f, 0.25f);
  ASSERT_GE(idx, 0);
  EXPECT_FALSE(curves.is_identity());
  EXPECT_FALSE(curves.delete_point(0, 0));
  EXPECT_TRUE(curves.delete_point(0, idx));
  EXPECT_TRUE(curves.is_identity());

  curves.add_point(0, 0.5f, 0.25f);
  std::uint8_t lut[hist::c_hist_bins][4];
  curves.bake(lut);
  EXPECT_EQ(lut[0][0], 0);
  EXPECT_EQ(lut[255][0], 255);
  EXPECT_NEAR(lut[127][0], 64, 1);
  EXPECT_EQ(lut[127][1], 127);
}

TEST(Hist, RgbCurvesResetChannel)
{
  hist::Rgb_curves curves;
  ASSERT_GE(curves.add_point(0, 0.5f, 0.25f), 0);
  ASSERT_GE(curves.add_point(1, 0.5f, 0.75f), 0);
  curves.reset_channel(0);
  EXPECT_EQ(curves.ch[0].pts.size(), 2u);
  EXPECT_EQ(curves.ch[1].pts.size(), 3u);
  EXPECT_FALSE(curves.is_identity());
  curves.reset_channel(1);
  EXPECT_TRUE(curves.is_identity());
}

TEST(Hist, SmoothChannelCopiesWhenRadiusZero)
{
  std::uint32_t src[hist::c_hist_bins];
  float         dst[hist::c_hist_bins];
  for (int i = 0; i < hist::c_hist_bins; ++i)
    src[i] = static_cast<std::uint32_t>(i);

  hist::smooth_channel(src, dst, 0.0f);
  for (int i = 0; i < hist::c_hist_bins; ++i)
    EXPECT_FLOAT_EQ(dst[i], static_cast<float>(src[i]));
}

TEST(Hist, SmoothChannelBlursSpike)
{
  std::uint32_t src[hist::c_hist_bins]{};
  float         dst[hist::c_hist_bins];
  src[128] = 1000;
  hist::smooth_channel(src, dst, 4.0f);
  EXPECT_GT(dst[127], 0.0f);
  EXPECT_GT(dst[129], 0.0f);
  EXPECT_LT(dst[128], 1000.0f);
}

TEST(Hist, FitCurvesFromPeakedHistogram)
{
  std::uint32_t bins[hist::c_hist_max_slot]{};
  bins[40]  = 50;
  bins[200] = 50;
  hist::Rgb_curves curves;
  hist::fit_curves_from_bins(curves, bins, 0.0f);
  EXPECT_FALSE(curves.is_identity());
  ASSERT_EQ(curves.ch[0].pts.size(), 4u);
  EXPECT_NEAR(curves.ch[0].pts[1].x, 40.0f / 255.0f, 1e-5);
  EXPECT_NEAR(curves.ch[0].pts[1].y, 0.0f, 1e-5);
  EXPECT_NEAR(curves.ch[0].pts[2].x, 200.0f / 255.0f, 1e-5);
  EXPECT_NEAR(curves.ch[0].pts[2].y, 1.0f, 1e-5);
  ASSERT_EQ(curves.ch[1].pts.size(), 2u);
  EXPECT_NEAR(curves.ch[1].pts[0].y, 0.0f, 1e-5);
  EXPECT_NEAR(curves.ch[1].pts[1].y, 1.0f, 1e-5);
}

TEST(Hist, FitCurvesEmptyIsIdentity)
{
  std::uint32_t    bins[hist::c_hist_max_slot]{};
  hist::Rgb_curves curves;
  hist::fit_curves_from_bins(curves, bins, 2.0f);
  EXPECT_TRUE(curves.is_identity());
}

TEST(Hist, RemapBinsIdentityCopies)
{
  std::uint32_t src[hist::c_hist_max_slot]{};
  src[40]  = 7;
  src[300] = 9;
  std::uint8_t lut[hist::c_hist_bins][4];
  hist::Rgb_curves{}.bake(lut);
  std::uint32_t dst[hist::c_hist_max_slot];
  hist::remap_bins_through_lut(src, lut, dst);
  EXPECT_EQ(dst[40], 7u);
  EXPECT_EQ(dst[300], 9u);
}

TEST(Hist, FitTwiceOnSourceMatches)
{
  std::uint32_t bins[hist::c_hist_max_slot]{};
  bins[40]  = 50;
  bins[200] = 50;
  hist::Rgb_curves a;
  hist::Rgb_curves b;
  hist::fit_curves_from_bins(a, bins, 0.0f);
  hist::fit_curves_from_bins(b, bins, 0.0f);
  ASSERT_EQ(a.ch[0].pts.size(), b.ch[0].pts.size());
  for (std::size_t i = 0; i < a.ch[0].pts.size(); ++i)
  {
    EXPECT_NEAR(a.ch[0].pts[i].x, b.ch[0].pts[i].x, 1e-5);
    EXPECT_NEAR(a.ch[0].pts[i].y, b.ch[0].pts[i].y, 1e-5);
  }
}

TEST(Hist, FitOnRemappedBinsDiffers)
{
  std::uint32_t src[hist::c_hist_max_slot]{};
  src[40]  = 50;
  src[200] = 50;
  hist::Rgb_curves from_src;
  hist::fit_curves_from_bins(from_src, src, 0.0f);
  std::uint8_t lut[hist::c_hist_bins][4];
  from_src.bake(lut);
  std::uint32_t remapped[hist::c_hist_max_slot];
  hist::remap_bins_through_lut(src, lut, remapped);
  hist::Rgb_curves from_remap;
  hist::fit_curves_from_bins(from_remap, remapped, 0.0f);
  ASSERT_GE(from_src.ch[0].pts.size(), 2u);
  ASSERT_GE(from_remap.ch[0].pts.size(), 2u);
  bool differ = from_src.ch[0].pts.size() != from_remap.ch[0].pts.size();
  const std::size_t n = (from_src.ch[0].pts.size() < from_remap.ch[0].pts.size()) ? from_src.ch[0].pts.size()
                                                                                 : from_remap.ch[0].pts.size();
  for (std::size_t i = 0; i < n; ++i)
  {
    if (std::fabs(from_src.ch[0].pts[i].x - from_remap.ch[0].pts[i].x) > 1e-4f)
      differ = true;
    if (std::fabs(from_src.ch[0].pts[i].y - from_remap.ch[0].pts[i].y) > 1e-4f)
      differ = true;
  }
  EXPECT_TRUE(differ);
}

TEST(UiPrefs, RoundTripAndClamp)
{
  ui::Ui_prefs p;
  p.ui_alpha    = 0.5f;
  p.window_fill = 0.25f;
  p.rounding    = 8.0f;
  p.frame_pad   = 6.0f;
  p.hist_pretty  = true;
  p.hist_overlay = false;
  p.hist_alpha   = 0.4f;
  p.hist_smooth  = 5.0f;

  std::string text;
  ASSERT_TRUE(ui::ui_prefs_to_text(p, text));
  EXPECT_NE(text.find("flightsim-ui-prefs 1"), std::string::npos);

  ui::Ui_prefs loaded;
  std::string  err;
  ASSERT_TRUE(ui::ui_prefs_from_text(text, loaded, err)) << err;
  EXPECT_NEAR(loaded.ui_alpha, 0.5f, 1e-5);
  EXPECT_NEAR(loaded.window_fill, 0.25f, 1e-5);
  EXPECT_NEAR(loaded.rounding, 8.0f, 1e-5);
  EXPECT_NEAR(loaded.frame_pad, 6.0f, 1e-5);
  EXPECT_TRUE(loaded.hist_pretty);
  EXPECT_FALSE(loaded.hist_overlay);
  EXPECT_NEAR(loaded.hist_alpha, 0.4f, 1e-5);
  EXPECT_NEAR(loaded.hist_smooth, 5.0f, 1e-5);

  ui::Ui_prefs migrated;
  ASSERT_TRUE(ui::ui_prefs_from_text("flightsim-ui-prefs 1\nhist_pretty 1\n", migrated, err)) << err;
  EXPECT_TRUE(migrated.hist_pretty);
  EXPECT_TRUE(migrated.hist_overlay);

  ui::Ui_prefs clamped;
  ASSERT_TRUE(ui::ui_prefs_from_text("flightsim-ui-prefs 1\nui_alpha 9\nhist_smooth 99\n", clamped, err)) << err;
  EXPECT_FLOAT_EQ(clamped.ui_alpha, ui::c_ui_alpha_max);
  EXPECT_FLOAT_EQ(clamped.hist_smooth, hist::c_hist_smooth_max);

  ui::Ui_prefs bad;
  EXPECT_FALSE(ui::ui_prefs_from_text("not-prefs\n", bad, err));
}

TEST(SessionPrefs, RoundTripAndClamp)
{
  ui::Session_prefs p;
  p.window_x   = 40;
  p.window_y   = 80;
  p.window_w   = 1600;
  p.window_h   = 900;
  p.maximized  = true;
  p.has_window = true;
  p.eye        = glm::dvec3(1.0e6, 2.0e6, 3.0e6);
  p.target     = glm::dvec3(10.0, 20.0, 30.0);
  p.up         = glm::dvec3(0.0, 0.0, 1.0);
  p.has_pose   = true;

  std::string text;
  ASSERT_TRUE(ui::session_prefs_to_text(p, text));
  EXPECT_NE(text.find("flightsim-session-prefs 1"), std::string::npos);

  ui::Session_prefs loaded;
  std::string       err;
  ASSERT_TRUE(ui::session_prefs_from_text(text, loaded, err)) << err;
  EXPECT_EQ(loaded.window_x, 40);
  EXPECT_EQ(loaded.window_y, 80);
  EXPECT_EQ(loaded.window_w, 1600);
  EXPECT_EQ(loaded.window_h, 900);
  EXPECT_TRUE(loaded.maximized);
  EXPECT_TRUE(loaded.has_window);
  EXPECT_NEAR(loaded.eye.x, 1.0e6, 1e-3);
  EXPECT_NEAR(loaded.target.y, 20.0, 1e-9);
  EXPECT_NEAR(loaded.up.z, 1.0, 1e-12);
  EXPECT_TRUE(loaded.has_pose);

  ui::Session_prefs tiny;
  ASSERT_TRUE(ui::session_prefs_from_text("flightsim-session-prefs 1\nwindow_w 8\nwindow_h 8\n", tiny, err)) << err;
  EXPECT_EQ(tiny.window_w, ui::c_session_min_window_w);
  EXPECT_EQ(tiny.window_h, ui::c_session_min_window_h);
  EXPECT_TRUE(tiny.has_window);
  EXPECT_FALSE(tiny.has_pose);

  ui::Session_prefs no_up;
  no_up.up = glm::dvec3(0.0);
  ui::clamp_session_prefs(no_up);
  EXPECT_NEAR(no_up.up.z, 1.0, 1e-12);

  ui::Session_prefs bad;
  EXPECT_FALSE(ui::session_prefs_from_text("not-prefs\n", bad, err));
}

TEST(OsmBuildings, LoadBundledMeshes)
{
  const std::filesystem::path meshes = std::filesystem::path(EMGUI_DATA_DIR) / "osm_buildings" / "meshes.bin";
  ASSERT_TRUE(std::filesystem::is_regular_file(meshes)) << meshes;

  globe::Osm_buildings buildings;
  std::string          err;
  ASSERT_TRUE(buildings.load(meshes.string(), err)) << err;
  ASSERT_GE(buildings.landmarks().size(), 10u);

  bool saw_burj = false;
  for (const globe::Osm_landmark& lm : buildings.landmarks())
  {
    EXPECT_FALSE(lm.id.empty());
    EXPECT_FALSE(lm.name.empty());
    EXPECT_FALSE(lm.osm.empty());
    EXPECT_GT(lm.view_alt_m, 10.0f);
    EXPECT_GT(lm.vertex_count, 0u);
    EXPECT_GT(lm.index_count, 0u);
    EXPECT_EQ(lm.index_count % 3u, 0u);
    if (lm.id == "burj_khalifa")
    {
      saw_burj = true;
      EXPECT_NEAR(lm.lat_deg, 25.1972, 0.01);
      EXPECT_NEAR(lm.lon_deg, 55.2744, 0.01);
    }
  }
  EXPECT_TRUE(saw_burj);

  const globe::Osm_landmark& burj = [&]() -> const globe::Osm_landmark& {
    for (const globe::Osm_landmark& lm : buildings.landmarks())
      if (lm.id == "burj_khalifa")
        return lm;
    return buildings.landmarks().front();
  }();

  glm::dvec3 eye, target, up;
  globe::Osm_buildings::fly_to_pose(burj, eye, target, up);
  EXPECT_NEAR(glm::length(target), 0.0, 1e-9);
  EXPECT_NEAR(glm::length(eye), geo::c_earth_radius + static_cast<double>(burj.view_alt_m), 1.0);
  EXPECT_GT(glm::length(up), 0.5);
}

TEST(OsmBuildings, RejectBadMagic)
{
  const std::filesystem::path tmp =
      std::filesystem::temp_directory_path() / "flightsim_osm_buildings_bad.bin";
  {
    std::ofstream out(tmp, std::ios::binary);
    out.write("XXXX", 4);
  }
  globe::Osm_buildings buildings;
  std::string          err;
  EXPECT_FALSE(buildings.load(tmp.string(), err));
  EXPECT_FALSE(err.empty());
  std::filesystem::remove(tmp);
}
