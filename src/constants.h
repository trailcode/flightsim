#pragma once

// Spherical Earth constants (ECEF frame).

namespace geo
{
// WGS84 mean radius in meters (spherical ECEF).
constexpr double c_wgs84_mean_radius_m = 6371008.8;

// Active globe radius for rendering/camera.
constexpr double c_earth_radius = c_wgs84_mean_radius_m;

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

// Conservative height range for Esri Terrain3D (service min/max about -450 / 8700 m).
// Used to pad tile OBBs so elevated meshes stay inside cull / near-far boxes.
constexpr double c_terrain_height_min_m = -500.0;
constexpr double c_terrain_height_max_m = 9000.0;
} // namespace geo
