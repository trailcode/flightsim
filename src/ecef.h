#pragma once

#include "constants.h"

#include <glm/glm.hpp>

#include <cmath>

namespace geo
{
struct Geodetic
{
  double lat_rad  = 0.0;
  double lon_rad  = 0.0;
  double height_m = 0.0; // meters above sphere surface
};

inline double wrap_lon_rad(double lon_rad)
{
  while (lon_rad > c_pi)
    lon_rad -= c_two_pi;
  while (lon_rad < -c_pi)
    lon_rad += c_two_pi;
  return lon_rad;
}

inline double clamp_lat_rad(double lat_rad)
{
  if (lat_rad > c_half_pi)
    return c_half_pi;
  if (lat_rad < -c_half_pi)
    return -c_half_pi;
  return lat_rad;
}

// Geodetic (sphere) -> ECEF.
inline glm::dvec3 geodetic_to_ecef(const Geodetic& g, double radius = c_earth_radius)
{
  const double lat     = clamp_lat_rad(g.lat_rad);
  const double lon     = wrap_lon_rad(g.lon_rad);
  const double r       = radius + g.height_m;
  const double cos_lat = std::cos(lat);
  return glm::dvec3(r * cos_lat * std::cos(lon), r * cos_lat * std::sin(lon), r * std::sin(lat));
}

// ECEF -> geodetic on sphere (height relative to radius).
inline Geodetic ecef_to_geodetic(const glm::dvec3& ecef, double radius = c_earth_radius)
{
  const double r = glm::length(ecef);
  Geodetic     out;
  if (r < 1e-12)
    return out;
  out.lat_rad  = std::asin(ecef.z / r);
  out.lon_rad  = std::atan2(ecef.y, ecef.x);
  out.height_m = r - radius;
  return out;
}

// Unit surface normal at geodetic position (sphere).
inline glm::dvec3 geodetic_normal(double lat_rad, double lon_rad)
{
  const double lat     = clamp_lat_rad(lat_rad);
  const double lon     = wrap_lon_rad(lon_rad);
  const double cos_lat = std::cos(lat);
  return glm::dvec3(cos_lat * std::cos(lon), cos_lat * std::sin(lon), std::sin(lat));
}

// Local East-North-Up basis at geodetic (sphere). Columns of returned matrix are E, N, U in ECEF.
inline glm::dmat3 enu_basis(double lat_rad, double lon_rad)
{
  const double lat     = clamp_lat_rad(lat_rad);
  const double lon     = wrap_lon_rad(lon_rad);
  const double sin_lat = std::sin(lat);
  const double cos_lat = std::cos(lat);
  const double sin_lon = std::sin(lon);
  const double cos_lon = std::cos(lon);

  const glm::dvec3 east(-sin_lon, cos_lon, 0.0);
  const glm::dvec3 north(-sin_lat * cos_lon, -sin_lat * sin_lon, cos_lat);
  const glm::dvec3 up(cos_lat * cos_lon, cos_lat * sin_lon, sin_lat);
  return glm::dmat3(east, north, up);
}
} // namespace geo
