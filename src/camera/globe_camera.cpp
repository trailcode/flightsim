#include "camera/globe_camera.h"

#include "geo/constants.h"

#include <algorithm>
#include <cmath>

namespace camera
{
Globe_camera::Globe_camera()
{
  set_view_lat_lon(20.0 * geo::c_deg_to_rad, -30.0 * geo::c_deg_to_rad);
}

void Globe_camera::set_distance(double distance)
{
  const double d = std::clamp(distance, m_min_distance, m_max_distance);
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
}

double Globe_camera::eye_lat() const
{
  return geo::ecef_to_geodetic(m_eye).lat_rad;
}

double Globe_camera::eye_lon() const
{
  return geo::ecef_to_geodetic(m_eye).lon_rad;
}

double Globe_camera::tilt_deg() const
{
  // Angle between view direction and nadir (toward Earth center).
  const glm::dvec3 nadir = glm::normalize(-m_eye);
  const glm::dvec3 view  = glm::normalize(m_target - m_eye);
  const double     c     = std::clamp(glm::dot(nadir, view), -1.0, 1.0);
  return std::acos(c) * geo::c_rad_to_deg;
}

glm::dmat4 Globe_camera::view_matrix() const
{
  return glm::lookAt(m_eye, m_target, m_up);
}

glm::dmat4 Globe_camera::projection_matrix(double aspect) const
{
  const double dist  = std::max(0.01, glm::length(m_eye));
  const double near_ = std::max(0.001, dist * 0.01);
  const double far_  = std::max(near_ * 10.0, dist + geo::c_earth_radius * 4.0);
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

bool Globe_camera::pick_globe_(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out)
{
  const double R    = geo::c_earth_radius;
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

void Globe_camera::arcball(double prev_x, double prev_y, double curr_x, double curr_y, double viewport_w,
                           double viewport_h)
{
  // Surface-pick arcball about Earth center:
  // 1. Cast rays through the previous and current cursor positions.
  // 2. Intersect each ray with the unit sphere; hits p0, p1 are the grab points.
  // 3. The shortest rotation that takes p0 -> p1 is the motion of the globe under the cursor.
  // 4. Apply the inverse of that rotation to eye/target/up so the grab tracks the cursor
  //    (moving the camera is equivalent to rotating the world the other way).
  // If either ray misses the globe, the drag is ignored for this sample.
  if (m_tilt_active)
    return;

  glm::dvec3 o0, d0, o1, d1;
  if (!unproject_ray_(prev_x, prev_y, viewport_w, viewport_h, o0, d0))
    return;
  if (!unproject_ray_(curr_x, curr_y, viewport_w, viewport_h, o1, d1))
    return;

  glm::dvec3 p0, p1;
  if (!pick_globe_(o0, d0, p0) || !pick_globe_(o1, d1, p1))
    return;

  // Directions from Earth center to each surface hit (unit sphere => normalize of hit).
  p0 = glm::normalize(p0);
  p1 = glm::normalize(p1);

  const double cos_angle = std::clamp(glm::dot(p0, p1), -1.0, 1.0);
  if (cos_angle > 0.999999)
    return; // negligible motion

  const glm::dquat q  = glm::rotation(p0, p1); // globe motion under the finger
  const glm::dquat qi = glm::inverse(q);       // same relative motion via the camera
  m_eye               = qi * m_eye;
  m_target            = qi * m_target;
  m_up                = glm::normalize(qi * m_up);
  clamp_eye_outside_globe_();
  orthonormalize_up_();
}

bool Globe_camera::begin_tilt(double x, double y, double viewport_w, double viewport_h)
{
  glm::dvec3 origin, dir;
  if (!unproject_ray_(x, y, viewport_w, viewport_h, origin, dir))
    return false;

  glm::dvec3 hit;
  if (!pick_globe_(origin, dir, hit))
    return false;

  m_tilt_pivot  = hit;
  m_target      = m_tilt_pivot;
  m_tilt_active = true;
  orthonormalize_up_();
  return true;
}

void Globe_camera::tilt_drag(double dx_pixels, double dy_pixels, double viewport_height)
{
  if (!m_tilt_active || viewport_height < 1.0)
    return;

  const double scale = geo::c_pi / viewport_height;

  // Horizontal: spin about Earth-center -> pick (radial through the click point).
  if (std::abs(dx_pixels) >= 1e-12)
  {
    const glm::dvec3 radial = glm::normalize(m_tilt_pivot);
    const glm::dquat q      = glm::angleAxis(-dx_pixels * scale, radial);
    m_eye                   = q * m_eye;
    m_target                = m_tilt_pivot;
    m_up                    = glm::normalize(q * m_up);
  }

  // Vertical: tilt about current screen right-to-left through the pick.
  if (std::abs(dy_pixels) >= 1e-12)
  {
    const glm::dvec3 forward   = glm::normalize(m_target - m_eye);
    const glm::dvec3 right     = glm::normalize(glm::cross(forward, m_up));
    const glm::dvec3 tilt_axis = -right;
    const glm::dquat q         = glm::angleAxis(dy_pixels * scale, tilt_axis);
    m_eye                      = m_tilt_pivot + q * (m_eye - m_tilt_pivot);
    m_target                   = m_tilt_pivot;
    m_up                       = glm::normalize(q * m_up);
  }

  clamp_eye_outside_globe_();
  orthonormalize_up_();
}

void Globe_camera::end_tilt()
{
  m_tilt_active = false;
}

void Globe_camera::zoom(double scroll_y)
{
  const double factor = std::exp(-scroll_y * 0.15);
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
} // namespace camera
