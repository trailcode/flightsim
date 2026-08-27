#pragma once

#include "ecef.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

namespace camera
{
constexpr double c_default_fovy_rad      = 0.7853981633974483; // 45 deg
constexpr double c_min_camera_altitude_m = 3.0;                // closest allowed distance above sea level

// Arcball about ECEF origin; pan/tilt/zoom pick a surface point at gesture start.
class Globe_camera
{
 public:
  Globe_camera();

  void set_distance(double distance);
  void set_range(double distance) { set_distance(distance); }
  void set_view_lat_lon(double lat_rad, double lon_rad);
  // Snap eye/target/up (replay). Ends pan/tilt/zoom; clamps eye outside the globe.
  void set_pose(const glm::dvec3& eye, const glm::dvec3& target, const glm::dvec3& up);

  double distance() const { return glm::length(m_eye); }
  // Approximate altitude above the sphere (meters); used for imagery LOD.
  double range() const;
  double fovy_rad() const { return m_fovy_rad; }
  double tilt_deg() const;

  double eye_lat() const;
  double eye_lon() const;
  double look_at_lat() const;
  double look_at_lon() const;

  glm::dvec3 eye_ecef() const { return m_eye; }
  glm::dvec3 target_ecef() const { return m_target; }
  glm::dvec3 up_ecef() const { return m_up; }
  glm::dmat4 view_matrix() const;
  // Altitude-heuristic near/far (used for picking and before any tiles are known).
  glm::dmat4 projection_matrix(double aspect) const;
  // Explicit near/far in meters (e.g. tightened to the current tile set); near/far are clamped sane.
  glm::dmat4 projection_matrix(double aspect, double near_m, double far_m) const;

  // LMB: host picks once at press (mesh, else sea-level), then drag rotates about Earth center.
  void       begin_arcball();
  void       begin_arcball_at(const glm::dvec3& pivot);
  void       arcball(double prev_x, double prev_y, double curr_x, double curr_y, double viewport_w, double viewport_h);
  void       end_arcball();
  bool       arcball_active() const { return m_arcball_active; }
  glm::dvec3 arcball_pivot() const { return m_arcball_pivot; }

  // RMB: pick earth point. Vertical = tilt about screen R->L; horizontal = spin about center->pick.
  // Shift: rotate about camera -> pick instead.
  bool       begin_tilt(double x, double y, double viewport_w, double viewport_h);
  bool       begin_tilt_at(const glm::dvec3& pivot);
  void       tilt_drag(double dx_pixels, double dy_pixels, double viewport_height, bool eye_to_pick = false);
  void       end_tilt();
  bool       tilt_active() const { return m_tilt_active; }
  glm::dvec3 tilt_pivot() const { return m_tilt_pivot; }

  // Yellow marker while RMB/pad tilt or MMB zoom has a grab pivot (not LMB pan).
  bool       pick_marker_active() const;
  glm::dvec3 pick_marker_pivot() const;

  bool        world_ray(double x, double y, double viewport_w, double viewport_h, glm::dvec3& origin, glm::dvec3& dir) const;
  static bool pick_sea_level(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out);

  // Zoom: scale eye/target about the globe point under (x,y) so that point stays under the cursor.
  // Falls back to zoom along eye->target if the ray misses the globe.
  void zoom(double scroll_y, double x, double y, double viewport_w, double viewport_h);
  void zoom_about(const glm::dvec3& pivot, double scroll_y);

  // MMB: pick once at press; zoom amount = signed distance from that press point.
  bool       begin_zoom(double x, double y, double viewport_w, double viewport_h);
  bool       begin_zoom_at(double x, double y, double viewport_w, double viewport_h, const glm::dvec3& pivot);
  void       zoom_drag(double x, double y, double viewport_height);
  void       end_zoom();
  bool       zoom_active() const { return m_zoom_active; }
  bool       zoom_has_pivot() const { return m_zoom_has_pivot; }
  glm::dvec3 zoom_pivot() const { return m_zoom_pivot; }

  // Rotate target/up about Earth-center -> eye (camera stays put). Positive = CW looking at Earth.
  void roll_about_radial(double radians);

  // Keyboard pan: rotate eye/target/up about Earth center. yaw > 0 = grab moves right; pitch > 0 = grab moves down.
  void orbit_about_origin(double yaw_rad, double pitch_rad);

  // FPV: yaw/pitch about the eye (target and up rotate; eye stays). yaw_right > 0 looks right; pitch_up > 0 looks up.
  void look_fpv(double yaw_right_rad, double pitch_up_rad);

  // FPV: translate eye and target along camera axes (meters). Look direction is preserved if the eye is clamped.
  void translate_fpv(double forward_m, double right_m, double up_m);

 private:
  bool unproject_ray_(double x, double y, double viewport_w, double viewport_h, glm::dvec3& origin, glm::dvec3& dir) const;
  static bool pick_sphere_(const glm::dvec3& origin, const glm::dvec3& dir, double radius, glm::dvec3& hit_out);
  static bool pick_globe_(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out);
  bool        pick_globe_or_horizon_(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out) const;
  bool        pick_arcball_hit_(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out) const;
  void        clamp_eye_outside_globe_();
  void        orthonormalize_up_();
  void        zoom_about_pivot_(const glm::dvec3& pivot, double factor);
  void        zoom_toward_target_(double factor);

  glm::dvec3 m_eye{geo::c_earth_radius * 2.5, 0.0, 0.0};
  glm::dvec3 m_target{0.0, 0.0, 0.0};
  glm::dvec3 m_up{0.0, 0.0, 1.0};

  glm::dvec3 m_arcball_pivot{0.0, 0.0, 0.0};
  bool       m_arcball_active    = false;
  bool       m_arcball_has_pivot = false;

  glm::dvec3 m_tilt_pivot{0.0, 0.0, 0.0};
  bool       m_tilt_active = false;

  glm::dvec3 m_zoom_pivot{0.0, 0.0, 0.0};
  glm::dvec3 m_zoom_eye0{0.0, 0.0, 0.0};
  glm::dvec3 m_zoom_target0{0.0, 0.0, 0.0};
  glm::dvec3 m_zoom_up0{0.0, 0.0, 1.0};
  double     m_zoom_start_x   = 0.0;
  double     m_zoom_start_y   = 0.0;
  bool       m_zoom_active    = false;
  bool       m_zoom_has_pivot = false;

  double m_fovy_rad     = c_default_fovy_rad;
  double m_min_distance = geo::c_earth_radius + c_min_camera_altitude_m;
  double m_max_distance = geo::c_earth_radius + 2.5e7;
};
} // namespace camera
