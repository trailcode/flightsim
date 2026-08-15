#include <gtest/gtest.h>

#include "globe_camera.h"
#include "constants.h"
#include "ecef.h"
#include "web_mercator.h"
#include "tile_obb.h"
#include "tile_selector.h"
#include "renderer.h"
#include "basemap_config.h"
#include "config_download.h"
#include "http_client.h"
#include "tile_cache.h"
#include "decoder_imagery.h"
#include "mesh_terrain.h"
#include "job_cpu.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <glm/glm.hpp>
#include <iterator>
#include <thread>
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

TEST(Globe, TileObbHasExtent)
{
  const globe::Tile_obb obb = globe::make_tile_obb({2, 1, 1});
  EXPECT_GT(obb.half.x, 0.0);
  EXPECT_GT(obb.half.y, 0.0);
  EXPECT_GT(glm::length(obb.axis[0]), 0.9);
  EXPECT_NEAR(glm::dot(obb.axis[0], obb.axis[1]), 0.0, 1e-6);
}

TEST(Globe, TileObbPadsTerrainHeight)
{
  // Fine tiles have little sphere curvature, so half.z is dominated by the Terrain3D pad.
  const globe::Tile_obb obb = globe::make_tile_obb({14, 100, 100});
  const double          pad_half = 0.5 * (geo::c_terrain_height_max_m - geo::c_terrain_height_min_m);
  EXPECT_GE(obb.half.z, pad_half - 50.0);
}

TEST(Globe, HorizonCullNadirVsFarSide)
{
  const glm::dvec3 eye(geo::c_earth_radius * 2.5, 0.0, 0.0); // above lat 0, lon 0

  // Tile under the nadir must be visible; a z=3 tile on the far side must be culled.
  EXPECT_TRUE(globe::tile_horizon_visible(geo::lon_lat_to_tile(0.0, 0.0, 3), eye));
  EXPECT_FALSE(globe::tile_horizon_visible(geo::lon_lat_to_tile(geo::c_pi * 0.999, 0.0, 3), eye));

  // Coarse ancestors of a visible region must never be horizon-culled.
  EXPECT_TRUE(globe::tile_horizon_visible(geo::Tile_id{0, 0, 0}, eye));
  EXPECT_TRUE(globe::tile_horizon_visible(geo::Tile_id{0, 0, 0},
                                          glm::dvec3(geo::c_earth_radius + 2000.0, 0.0, 0.0)));
}

namespace
{
globe::Tile_select_params make_select_params_(const camera::Globe_camera& cam, int viewport_w, int viewport_h)
{
  globe::Tile_select_params params{};
  params.cam        = &cam;
  params.view_proj  = cam.projection_matrix(static_cast<double>(viewport_w) / static_cast<double>(viewport_h)) *
                     cam.view_matrix();
  params.viewport_w = viewport_w;
  params.viewport_h = viewport_h;
  return params;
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

    globe::Tile_selector_stats stats{};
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
  // Regression: eye inside the ~9 km Terrain3D OBB pad made geometric SSE use dist = 1 m,
  // so LOD jumped from ~z18 to basemap max_z (22) and DFS spent the budget on a postage stamp.
  camera::Globe_camera cam;
  cam.set_view_lat_lon(40.0 * geo::c_deg_to_rad, -105.0 * geo::c_deg_to_rad);
  cam.set_distance(geo::c_earth_radius + 500.0);

  globe::Tile_select_params params = make_select_params_(cam, 1280, 720);
  params.max_z                     = 22;
  params.max_tiles                 = 1024;

  globe::Tile_selector_stats stats{};
  const std::vector<geo::Tile_id> tiles = globe::select_tiles(params, &stats);
  EXPECT_FALSE(tiles.empty());
  EXPECT_GE(stats.tile_count, 16);
  EXPECT_GE(stats.selected_level_max, 14);
  EXPECT_LE(stats.selected_level_max, 20);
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

  const auto path = std::filesystem::path(__FILE__).parent_path() / "data" / "esri_no_data.jpg";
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
  EXPECT_EQ(tiles::elevation_mesh_res(img, geo::parent_tile(geo::parent_tile(img))),
            tiles::c_elevation_mesh_res_at_match / 4);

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
  elev.width     = 2;
  elev.height    = 2;
  elev.heights_m = {500.0f, 500.0f, 500.0f, 500.0f};
  const tiles::Mesh_terrain high = tiles::build_mesh_terrain(id, &elev, 4);
  ASSERT_EQ(high.vertices.size(), sea.vertices.size());
  for (const tiles::Mesh_terrain_vertex& vtx : high.vertices)
  {
    const glm::dvec3 p(high.origin_x + vtx.px, high.origin_y + vtx.py, high.origin_z + vtx.pz);
    EXPECT_NEAR(glm::length(p), geo::c_earth_radius + 500.0, 1.0);
  }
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

TEST(Tiles, JobCpuCompletesOnPoll)
{
  tiles::Job_cpu     jobs(2);
  std::atomic<int>   work_n{0};
  int                done_n = 0;
  jobs.submit([&]() { work_n.store(7); }, [&]() { done_n = work_n.load(); });

  for (int i = 0; i < 200 && done_n == 0; ++i)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    jobs.poll();
  }
  EXPECT_EQ(done_n, 7);
}
