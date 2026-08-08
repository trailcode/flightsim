#pragma once

#include "geo/ecef.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

namespace camera
{
constexpr double c_default_fovy_rad = 0.7853981633974483; // 45 deg

// Globe arcball: orbit about ECEF origin. Drag keeps the grabbed surface point under the cursor.
class Globe_camera
{
 public:
  void set_distance(double distance);
  void set_range(double distance) { set_distance(distance); }

  void set_view_lat_lon(double lat_rad, double lon_rad);

  double distance() const { return m_distance; }
  double range() const { return m_distance; }
  double fovy_rad() const { return m_fovy_rad; }

  double eye_lat() const;
  double eye_lon() const;
  double look_at_lat() const { return eye_lat(); }
  double look_at_lon() const { return eye_lon(); }

  glm::dvec3 eye_ecef() const;
  glm::dvec3 target_ecef() const { return glm::dvec3(0.0); }
  glm::dvec3 up_ecef() const;
  glm::dmat4 view_matrix() const;
  glm::dmat4 projection_matrix(double aspect) const;

  // Pixel cursor positions in the same space as viewport_w/h (e.g. ImGui DisplaySize).
  void arcball(double prev_x, double prev_y, double curr_x, double curr_y, double viewport_w, double viewport_h);

  void zoom(double scroll_y);

 private:
  bool         unproject_ray_(double x, double y, double viewport_w, double viewport_h, glm::dvec3& origin,
                              glm::dvec3& dir) const;
  static bool  pick_globe_(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out);

  double     m_distance   = 3.0;
  double     m_fovy_rad   = c_default_fovy_rad;
  glm::dquat m_rotation{1.0, 0.0, 0.0, 0.0};
  double     m_min_distance = 1.15;
  double     m_max_distance = 20.0;
};
} // namespace camera
