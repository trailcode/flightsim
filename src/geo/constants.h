#pragma once

// Spherical Earth constants (ECEF frame).

namespace geo
{
// Active globe radius for rendering/camera (unit sphere while debugging).
constexpr double c_earth_radius = 1.0;

// WGS84 mean radius in meters (for later real-world scale).
constexpr double c_wgs84_mean_radius_m = 6371008.8;

constexpr double c_pi      = 3.14159265358979323846;
constexpr double c_two_pi  = 6.28318530717958647692;
constexpr double c_half_pi = 1.57079632679489661923;
constexpr double c_deg_to_rad = c_pi / 180.0;
constexpr double c_rad_to_deg = 180.0 / c_pi;

// Web Mercator (EPSG:3857) tiling scheme used by ArcGIS Online.
constexpr double c_web_mercator_earth_radius_m = 6378137.0;
constexpr double c_web_mercator_origin_x       = -20037508.342789244;
constexpr double c_web_mercator_origin_y       = 20037508.342789244;
constexpr double c_web_mercator_extent_m       = 20037508.342789244 * 2.0;
constexpr int    c_web_mercator_tile_size_px   = 256;
} // namespace geo
