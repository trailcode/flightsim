#include "globe_camera.h"

#include "constants.h"

#include <algorithm>
#include <cmath>

namespace camera
{
Globe_camera::Globe_camera() { set_view_lat_lon(20.0 * geo::c_deg_to_rad, -30.0 * geo::c_deg_to_rad); }

void Globe_camera::set_distance(double distance)
{
  const double     d   = std::clamp(distance, m_min_distance, m_max_distance);
  const glm::dvec3 dir = glm::normalize(m_eye);
  m_eye                = dir * d;
  clamp_eye_outside_globe_();
  orthonormalize_up_();
}

void Globe_camera::set_view_lat_lon(double lat_rad, double lon_rad)
{
  const double dist = std::clamp(glm::length(m_eye), m_min_distance, m_max_distance);
  m_eye             = geo::geodetic_normal(lat_rad, lon_rad) * dist;
  m_target          = glm::dvec3(0.0);
  m_up              = geo::enu_basis(lat_rad, lon_rad)[2];
  orthonormalize_up_();
  m_tilt_active = false;
  end_zoom();
}

void Globe_camera::set_pose(const glm::dvec3& eye, const glm::dvec3& target, const glm::dvec3& up)
{
  m_eye    = eye;
  m_target = target;
  m_up     = up;
  clamp_eye_outside_globe_();
  orthonormalize_up_();
  m_arcball_active    = false;
  m_arcball_has_pivot = false;
  m_tilt_active       = false;
  end_zoom();
}

double Globe_camera::range() const { return std::max(1.0, glm::length(m_eye) - geo::c_earth_radius); }

double Globe_camera::eye_lat() const { return geo::ecef_to_geodetic(m_eye).lat_rad; }

double Globe_camera::eye_lon() const { return geo::ecef_to_geodetic(m_eye).lon_rad; }

double Globe_camera::look_at_lat() const
{
  // Prefer surface/target pick when target is away from Earth center; else eye nadir.
  if (glm::length(m_target) > geo::c_earth_radius * 0.1)
    return geo::ecef_to_geodetic(m_target).lat_rad;

  return eye_lat();
}

double Globe_camera::look_at_lon() const
{
  if (glm::length(m_target) > geo::c_earth_radius * 0.1)
    return geo::ecef_to_geodetic(m_target).lon_rad;

  return eye_lon();
}

double Globe_camera::tilt_deg() const
{
  // Angle between view direction and nadir (toward Earth center).
  const glm::dvec3 nadir = glm::normalize(-m_eye);
  const glm::dvec3 view  = glm::normalize(m_target - m_eye);
  const double     c     = std::clamp(glm::dot(nadir, view), -1.0, 1.0);
  return std::acos(c) * geo::c_rad_to_deg;
}

glm::dmat4 Globe_camera::view_matrix() const { return glm::lookAt(m_eye, m_target, m_up); }

glm::dmat4 Globe_camera::projection_matrix(double aspect) const
{
  const double alt = range();
  // Soft near plane when close so sea-level tiles under the camera are not clipped away.
  const double near_ = std::max(0.05, std::min(alt * 0.02, alt * 0.25));
  const double far_  = std::max(near_ * 100.0, glm::length(m_eye) + geo::c_earth_radius * 2.0);
  return glm::perspective(m_fovy_rad, aspect, near_, far_);
}

glm::dmat4 Globe_camera::projection_matrix(double aspect, double near_m, double far_m) const
{
  const double near_ = std::max(0.01, near_m);
  const double far_  = std::max(near_ * 1.01, far_m);
  return glm::perspective(m_fovy_rad, aspect, near_, far_);
}

void Globe_camera::orthonormalize_up_()
{
  const glm::dvec3 forward = glm::normalize(m_target - m_eye);
  m_up                     = m_up - forward * glm::dot(m_up, forward);
  if (glm::dot(m_up, m_up) < 1e-12)
  {
    glm::dvec3 alt(0.0, 0.0, 1.0);
    if (std::abs(glm::dot(alt, forward)) > 0.9)
      alt = glm::dvec3(0.0, 1.0, 0.0);

    m_up = alt - forward * glm::dot(alt, forward);
  }
  m_up = glm::normalize(m_up);
}

void Globe_camera::clamp_eye_outside_globe_()
{
  const double len = glm::length(m_eye);
  if (len < m_min_distance)
    m_eye *= (m_min_distance / std::max(len, 1e-12));
  else if (len > m_max_distance)
    m_eye *= (m_max_distance / len);
}

bool Globe_camera::unproject_ray_(double x, double y, double viewport_w, double viewport_h, glm::dvec3& origin,
                                  glm::dvec3& dir) const
{
  if (viewport_w < 1.0 || viewport_h < 1.0)
    return false;

  const double aspect = viewport_w / viewport_h;
  const double ndc_x  = (2.0 * x / viewport_w) - 1.0;
  const double ndc_y  = 1.0 - (2.0 * y / viewport_h);

  const glm::dmat4 inv_view = glm::inverse(view_matrix());
  const glm::dmat4 inv_proj = glm::inverse(projection_matrix(aspect));

  glm::dvec4 view_near = inv_proj * glm::dvec4(ndc_x, ndc_y, -1.0, 1.0);
  if (std::abs(view_near.w) > 1e-12)
    view_near /= view_near.w;

  const glm::dvec3 dir_view  = glm::normalize(glm::dvec3(view_near));
  const glm::dvec4 dir_world = inv_view * glm::dvec4(dir_view, 0.0);

  origin = m_eye;
  dir    = glm::normalize(glm::dvec3(dir_world));
  return true;
}

bool Globe_camera::pick_sphere_(const glm::dvec3& origin, const glm::dvec3& dir, double radius, glm::dvec3& hit_out)
{
  if (radius < 1.0)
    return false;

  const double R    = radius;
  const double b    = glm::dot(origin, dir);
  const double c    = glm::dot(origin, origin) - R * R;
  const double disc = b * b - c;
  if (disc < 0.0)
    return false;

  const double s = std::sqrt(disc);
  double       t = -b - s;
  if (t < 1e-6)
    t = -b + s;

  if (t < 1e-6)
    return false;

  hit_out = origin + dir * t;
  return true;
}

bool Globe_camera::pick_globe_(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out)
{
  return pick_sphere_(origin, dir, geo::c_earth_radius, hit_out);
}

// Sphere pick, or tangent plane at the current look point (keeps close-up LMB pan alive when a
// ray grazes past the limb / into the sky).
bool Globe_camera::pick_globe_or_horizon_(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out) const
{
  if (pick_globe_(origin, dir, hit_out))
    return true;

  const double R      = geo::c_earth_radius;
  glm::dvec3   anchor = m_target;
  if (glm::length(anchor) < R * 0.1)
    anchor = m_eye;
  const double al = glm::length(anchor);
  if (al < 1e-12)
    return false;
  anchor                  = (anchor / al) * R;
  const glm::dvec3 normal = anchor / R;

  const double denom = glm::dot(normal, dir);
  if (std::abs(denom) < 1e-12)
    return false;
  const double t = glm::dot(normal, anchor - origin) / denom;
  if (t < 1e-6)
    return false;

  hit_out = origin + dir * t;
  return true;
}

bool Globe_camera::pick_arcball_hit_(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out) const
{
  if (!m_arcball_has_pivot)
    return pick_globe_or_horizon_(origin, dir, hit_out);

  const double R = glm::length(m_arcball_pivot);
  if (R < 1.0)
    return pick_globe_or_horizon_(origin, dir, hit_out);

  // Eye inside the grab sphere (below a peak): far-side sphere hit is the wrong hemisphere.
  if (glm::length(origin) > R + 1.0)
  {
    if (pick_sphere_(origin, dir, R, hit_out))
      return true;
  }

  const glm::dvec3 normal = m_arcball_pivot / R;
  const double     denom  = glm::dot(normal, dir);
  if (std::abs(denom) < 1e-12)
    return false;
  const double t = glm::dot(normal, m_arcball_pivot - origin) / denom;
  if (t < 1e-6)
    return false;

  hit_out = origin + dir * t;
  return true;
}

void Globe_camera::begin_arcball()
{
  m_arcball_active    = true;
  m_arcball_has_pivot = false;
  m_arcball_pivot     = {};
}

void Globe_camera::begin_arcball_at(const glm::dvec3& pivot)
{
  m_arcball_pivot     = pivot;
  m_arcball_has_pivot = true;
  m_arcball_active    = true;
}

void Globe_camera::end_arcball()
{
  m_arcball_active    = false;
  m_arcball_has_pivot = false;
}

void Globe_camera::arcball(double prev_x, double prev_y, double curr_x, double curr_y, double viewport_w, double viewport_h)
{
  // Surface-pick arcball about Earth center:
  // 1. Cast rays through the previous and current cursor positions.
  // 2. Intersect each ray with the grab sphere (press pick) or sea-level sphere.
  // 3. The shortest rotation that takes p0 -> p1 is the motion of the globe under the cursor.
  // 4. Apply the inverse of that rotation to eye/target/up so the grab tracks the cursor
  //    (moving the camera is equivalent to rotating the world the other way).
  // If either ray misses, the drag is ignored for this sample.
  if (m_tilt_active)
    return;

  glm::dvec3 o0, d0, o1, d1;
  if (!unproject_ray_(prev_x, prev_y, viewport_w, viewport_h, o0, d0))
    return;
  if (!unproject_ray_(curr_x, curr_y, viewport_w, viewport_h, o1, d1))
    return;

  glm::dvec3 p0, p1;
  if (!pick_arcball_hit_(o0, d0, p0) || !pick_arcball_hit_(o1, d1, p1))
    return;

  // Directions from Earth center to each surface hit (unit sphere => normalize of hit).
  p0 = glm::normalize(p0);
  p1 = glm::normalize(p1);

  // Skip only truly degenerate samples. A cos threshold like 0.999999 rejects ~9 km of
  // ground motion -- when zoomed in that drops almost every LMB drag frame.
  const glm::dvec3 axis  = glm::cross(p0, p1);
  const double     sin_a = glm::length(axis);
  if (sin_a < 1e-15)
    return;

  const glm::dquat q  = glm::rotation(p0, p1); // globe motion under the finger
  const glm::dquat qi = glm::inverse(q);       // same relative motion via the camera
  m_eye               = qi * m_eye;
  m_target            = qi * m_target;
  m_up                = glm::normalize(qi * m_up);
  clamp_eye_outside_globe_();
  orthonormalize_up_();
}

bool Globe_camera::world_ray(double x, double y, double viewport_w, double viewport_h, glm::dvec3& origin,
                             glm::dvec3& dir) const
{
  return unproject_ray_(x, y, viewport_w, viewport_h, origin, dir);
}

bool Globe_camera::pick_sea_level(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out)
{
  return pick_globe_(origin, dir, hit_out);
}

bool Globe_camera::begin_tilt(double x, double y, double viewport_w, double viewport_h)
{
  glm::dvec3 origin, dir;
  if (!unproject_ray_(x, y, viewport_w, viewport_h, origin, dir))
    return false;

  glm::dvec3 hit;
  if (!pick_globe_(origin, dir, hit))
    return false;

  return begin_tilt_at(hit);
}

bool Globe_camera::begin_tilt_at(const glm::dvec3& pivot)
{
  m_tilt_pivot  = pivot;
  m_tilt_active = true;
  return true;
}

void Globe_camera::tilt_drag(double dx_pixels, double dy_pixels, double viewport_height, bool eye_to_pick)
{
  if (!m_tilt_active || viewport_height < 1.0)
    return;

  const double scale = geo::c_pi / viewport_height;

  if (eye_to_pick)
  {
    const glm::dvec3 to_pick = m_tilt_pivot - m_eye;
    if (glm::dot(to_pick, to_pick) < 1e-12)
      return;

    const double ang = (-dx_pixels + dy_pixels) * scale;
    if (std::abs(ang) < 1e-15)
      return;

    const glm::dquat q = glm::angleAxis(ang, glm::normalize(to_pick));
    m_target           = m_eye + q * (m_target - m_eye);
    m_up               = glm::normalize(q * m_up);
    orthonormalize_up_();
    return;
  }

  // Horizontal: spin eye/target/up about Earth-center -> pick (radial through the click point).
  if (std::abs(dx_pixels) >= 1e-12)
  {
    const glm::dvec3 radial = glm::normalize(m_tilt_pivot);
    const glm::dquat q      = glm::angleAxis(-dx_pixels * scale, radial);
    m_eye                   = q * m_eye;
    m_target                = q * m_target;
    m_up                    = glm::normalize(q * m_up);
  }

  // Vertical: tilt the whole camera rig about screen right-to-left through the pick.
  if (std::abs(dy_pixels) >= 1e-12)
  {
    const glm::dvec3 forward   = glm::normalize(m_target - m_eye);
    const glm::dvec3 right     = glm::normalize(glm::cross(forward, m_up));
    const glm::dvec3 tilt_axis = -right;
    const glm::dquat q         = glm::angleAxis(dy_pixels * scale, tilt_axis);
    m_eye                      = m_tilt_pivot + q * (m_eye - m_tilt_pivot);
    m_target                   = m_tilt_pivot + q * (m_target - m_tilt_pivot);
    m_up                       = glm::normalize(q * m_up);
  }

  clamp_eye_outside_globe_();
  orthonormalize_up_();
}

void Globe_camera::end_tilt() { m_tilt_active = false; }

bool Globe_camera::pick_marker_active() const
{
  if (m_tilt_active)
    return true;
  return m_zoom_active && m_zoom_has_pivot;
}

glm::dvec3 Globe_camera::pick_marker_pivot() const
{
  if (m_tilt_active)
    return m_tilt_pivot;
  if (m_zoom_active && m_zoom_has_pivot)
    return m_zoom_pivot;
  return m_arcball_pivot;
}

void Globe_camera::zoom_toward_target_(double factor)
{
  glm::dvec3   offset = m_eye - m_target;
  const double len    = glm::length(offset);
  if (len < 1e-9)
  {
    set_distance(glm::length(m_eye) * factor);
    return;
  }
  offset *= factor;
  m_eye = m_target + offset;
  clamp_eye_outside_globe_();
  orthonormalize_up_();
}

void Globe_camera::zoom_about_pivot_(const glm::dvec3& pivot, double factor)
{
  if (std::abs(factor - 1.0) < 1e-12)
    return;

  // Homothety about the pick: same look orientation, pick stays on the same camera ray
  // (hence under the same screen pixel).
  const glm::dvec3 d       = m_eye - pivot;
  glm::dvec3       new_eye = pivot + d * factor;
  double           len     = glm::length(new_eye);

  if (len < m_min_distance || len > m_max_distance)
  {
    const double R = (len < m_min_distance) ? m_min_distance : m_max_distance;
    const double a = glm::dot(d, d);
    if (a < 1e-18)
      return;
    // |pivot + f*d| = R  =>  a f^2 + 2 (pivot.d) f + (|pivot|^2 - R^2) = 0
    const double b    = glm::dot(pivot, d);
    const double c    = glm::dot(pivot, pivot) - R * R;
    const double disc = b * b - a * c;
    if (disc < 0.0)
      return;
    const double s   = std::sqrt(disc);
    const double f1  = (-b - s) / a;
    const double f2  = (-b + s) / a;
    double       f   = factor;
    const bool   ok1 = f1 > 1e-6;
    const bool   ok2 = f2 > 1e-6;
    if (!ok1 && !ok2)
      return;
    if (!ok1)
      f = f2;
    else if (!ok2)
      f = f1;
    else
      f = (std::abs(f1 - factor) < std::abs(f2 - factor)) ? f1 : f2;
    factor  = f;
    new_eye = pivot + d * factor;
  }

  m_eye    = new_eye;
  m_target = pivot + (m_target - pivot) * factor;
  orthonormalize_up_();
}

void Globe_camera::zoom(double scroll_y, double x, double y, double viewport_w, double viewport_h)
{
  const double factor = std::exp(-scroll_y * 0.15);
  if (std::abs(factor - 1.0) < 1e-12)
    return;

  glm::dvec3 origin, dir;
  glm::dvec3 hit;
  if (unproject_ray_(x, y, viewport_w, viewport_h, origin, dir) && pick_globe_(origin, dir, hit))
    zoom_about_pivot_(hit, factor);
  else
    zoom_toward_target_(factor);
}

void Globe_camera::zoom_about(const glm::dvec3& pivot, double scroll_y)
{
  const double factor = std::exp(-scroll_y * 0.15);
  zoom_about_pivot_(pivot, factor);
}

bool Globe_camera::begin_zoom(double x, double y, double viewport_w, double viewport_h)
{
  glm::dvec3 origin, dir;
  glm::dvec3 hit;
  if (unproject_ray_(x, y, viewport_w, viewport_h, origin, dir) && pick_globe_(origin, dir, hit))
    return begin_zoom_at(x, y, viewport_w, viewport_h, hit);

  m_zoom_active    = true;
  m_zoom_has_pivot = false;
  m_zoom_start_x   = x;
  m_zoom_start_y   = y;
  m_zoom_eye0      = m_eye;
  m_zoom_target0   = m_target;
  m_zoom_up0       = m_up;
  return true;
}

bool Globe_camera::begin_zoom_at(double x, double y, double viewport_w, double viewport_h, const glm::dvec3& pivot)
{
  (void)viewport_w;
  (void)viewport_h;
  m_zoom_active    = true;
  m_zoom_has_pivot = true;
  m_zoom_pivot     = pivot;
  m_zoom_start_x   = x;
  m_zoom_start_y   = y;
  m_zoom_eye0      = m_eye;
  m_zoom_target0   = m_target;
  m_zoom_up0       = m_up;
  return true;
}

void Globe_camera::zoom_drag(double x, double y, double viewport_height)
{
  if (!m_zoom_active || viewport_height < 1.0)
    return;

  // Restore pose at press, then apply zoom from total drag distance (not frame deltas).
  m_eye    = m_zoom_eye0;
  m_target = m_zoom_target0;
  m_up     = m_zoom_up0;

  const double dx       = x - m_zoom_start_x;
  const double dy       = y - m_zoom_start_y;
  const double distance = std::sqrt(dx * dx + dy * dy);
  // Magnitude = distance from press; sign from vertical (up = in, down = out).
  if (distance < 1e-6 || std::abs(dy) < 1e-6)
    return;

  const double signed_dist = std::copysign(distance, dy);
  const double factor      = std::exp(signed_dist * (3.0 / viewport_height));
  if (std::abs(factor - 1.0) < 1e-12)
    return;

  if (m_zoom_has_pivot)
    zoom_about_pivot_(m_zoom_pivot, factor);
  else
    zoom_toward_target_(factor);
}

void Globe_camera::end_zoom()
{
  m_zoom_active    = false;
  m_zoom_has_pivot = false;
}

void Globe_camera::roll_about_radial(double radians)
{
  if (std::abs(radians) < 1e-12)
    return;

  const double elen = glm::length(m_eye);
  if (elen < 1e-12)
    return;

  const glm::dquat q = glm::angleAxis(radians, m_eye / elen);
  m_target           = q * m_target;
  m_up               = glm::normalize(q * m_up);
  orthonormalize_up_();
}

void Globe_camera::orbit_about_origin(double yaw_rad, double pitch_rad)
{
  if (m_tilt_active)
    return;

  if (std::abs(yaw_rad) < 1e-15 && std::abs(pitch_rad) < 1e-15)
    return;

  const glm::dvec3 forward = glm::normalize(m_target - m_eye);
  glm::dvec3       right   = glm::cross(forward, m_up);
  if (glm::dot(right, right) < 1e-16)
    return;
  right = glm::normalize(right);

  glm::dquat q(1.0, 0.0, 0.0, 0.0);
  if (std::abs(yaw_rad) >= 1e-15)
    q = glm::angleAxis(yaw_rad, m_up) * q;

  if (std::abs(pitch_rad) >= 1e-15)
    q = glm::angleAxis(-pitch_rad, right) * q;

  m_eye    = q * m_eye;
  m_target = q * m_target;
  m_up     = glm::normalize(q * m_up);
  clamp_eye_outside_globe_();
  orthonormalize_up_();
}

void Globe_camera::look_fpv(double yaw_right_rad, double pitch_up_rad)
{
  if (std::abs(yaw_right_rad) < 1e-15 && std::abs(pitch_up_rad) < 1e-15)
    return;

  const glm::dvec3 forward = glm::normalize(m_target - m_eye);
  glm::dvec3       right   = glm::cross(forward, m_up);
  if (glm::dot(right, right) < 1e-16)
    return;

  right = glm::normalize(right);

  glm::dquat q(1.0, 0.0, 0.0, 0.0);
  if (std::abs(yaw_right_rad) >= 1e-15)
    q = glm::angleAxis(-yaw_right_rad, m_up) * q;

  if (std::abs(pitch_up_rad) >= 1e-15)
    q = glm::angleAxis(pitch_up_rad, right) * q;

  m_up     = glm::normalize(q * m_up);
  m_target = m_eye + q * (m_target - m_eye);
  orthonormalize_up_();
}

void Globe_camera::translate_fpv(double forward_m, double right_m, double up_m)
{
  if (std::abs(forward_m) < 1e-15 && std::abs(right_m) < 1e-15 && std::abs(up_m) < 1e-15)
    return;

  const glm::dvec3 forward = glm::normalize(m_target - m_eye);
  glm::dvec3       right   = glm::cross(forward, m_up);
  if (glm::dot(right, right) < 1e-16)
    return;

  right                 = glm::normalize(right);
  const glm::dvec3 up   = glm::normalize(glm::cross(right, forward));
  const glm::dvec3 look = m_target - m_eye;
  m_eye += forward * forward_m + right * right_m + up * up_m;
  clamp_eye_outside_globe_();
  m_target = m_eye + look;
  orthonormalize_up_();
}
} // namespace camera
