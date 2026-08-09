#pragma once

#include "geo/ecef.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

namespace camera
{
constexpr double c_default_fovy_rad = 0.7853981633974483; // 45 deg

// Arcball about ECEF origin; tilt pivots about a picked surface point on a screen-horizontal axis.
class Globe_camera
{
 public:
  Globe_camera();

  void set_distance(double distance);
  void set_range(double distance) { set_distance(distance); }
  void set_view_lat_lon(double lat_rad, double lon_rad);

  double distance() const { return glm::length(m_eye); }
  double range() const { return distance(); }
  double fovy_rad() const { return m_fovy_rad; }
  double tilt_deg() const;

  double eye_lat() const;
  double eye_lon() const;
  double look_at_lat() const { return eye_lat(); }
  double look_at_lon() const { return eye_lon(); }

  glm::dvec3 eye_ecef() const { return m_eye; }
  glm::dvec3 target_ecef() const { return m_target; }
  glm::dvec3 up_ecef() const { return m_up; }
  glm::dmat4 view_matrix() const;
  glm::dmat4 projection_matrix(double aspect) const;

  void arcball(double prev_x, double prev_y, double curr_x, double curr_y, double viewport_w, double viewport_h);

  // RMB: pick earth point, axis = screen right-to-left through that point; drag rotates about it.
  bool begin_tilt(double x, double y, double viewport_w, double viewport_h);
  void tilt_drag(double dy_pixels, double viewport_height);
  void end_tilt();

  void zoom(double scroll_y);

 private:
  bool        unproject_ray_(double x, double y, double viewport_w, double viewport_h, glm::dvec3& origin,
                             glm::dvec3& dir) const;
  static bool pick_globe_(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out);
  void        clamp_eye_outside_globe_();
  void        orthonormalize_up_();

  glm::dvec3 m_eye{3.0, 0.0, 0.0};
  glm::dvec3 m_target{0.0, 0.0, 0.0};
  glm::dvec3 m_up{0.0, 0.0, 1.0};

  glm::dvec3 m_tilt_pivot{0.0, 0.0, 0.0};
  glm::dvec3 m_tilt_axis{0.0, 1.0, 0.0};
  bool       m_tilt_active = false;

  double m_fovy_rad     = c_default_fovy_rad;
  double m_min_distance = 1.15;
  double m_max_distance = 20.0;
};
} // namespace camera
