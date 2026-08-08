#include <gtest/gtest.h>

#include "geo/constants.h"
#include "geo/ecef.h"
#include "geo/web_mercator.h"
#include "renderer.h"

#include <cmath>
#include <glm/glm.hpp>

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
