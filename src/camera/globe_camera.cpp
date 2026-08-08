#include "camera/globe_camera.h"

#include "geo/constants.h"

#include <algorithm>
#include <cmath>

namespace camera
{
namespace
{
constexpr glm::dvec3 c_default_eye_dir(1.0, 0.0, 0.0);
constexpr glm::dvec3 c_default_up(0.0, 0.0, 1.0);
} // namespace

void Globe_camera::set_distance(double distance)
{
  m_distance = std::clamp(distance, m_min_distance, m_max_distance);
}

void Globe_camera::set_view_lat_lon(double lat_rad, double lon_rad)
{
  const glm::dvec3 to = geo::geodetic_normal(lat_rad, lon_rad);
  m_rotation          = glm::rotation(c_default_eye_dir, to);
}

double Globe_camera::eye_lat() const
{
  return geo::ecef_to_geodetic(eye_ecef()).lat_rad;
}

double Globe_camera::eye_lon() const
{
  return geo::ecef_to_geodetic(eye_ecef()).lon_rad;
}

glm::dvec3 Globe_camera::eye_ecef() const
{
  return glm::normalize(m_rotation * c_default_eye_dir) * m_distance;
}

glm::dvec3 Globe_camera::up_ecef() const
{
  const glm::dvec3 eye_dir = glm::normalize(eye_ecef());
  glm::dvec3       up      = m_rotation * c_default_up;
  up                       = up - eye_dir * glm::dot(up, eye_dir);
  if (glm::dot(up, up) < 1e-12)
  {
    const glm::dvec3 alt = m_rotation * glm::dvec3(0.0, 1.0, 0.0);
    up                   = alt - eye_dir * glm::dot(alt, eye_dir);
  }
  return glm::normalize(up);
}

glm::dmat4 Globe_camera::view_matrix() const
{
  return glm::lookAt(eye_ecef(), target_ecef(), up_ecef());
}

glm::dmat4 Globe_camera::projection_matrix(double aspect) const
{
  const double dist  = std::max(0.01, m_distance);
  const double near_ = std::max(0.001, dist * 0.01);
  const double far_  = std::max(near_ * 10.0, dist + geo::c_earth_radius * 4.0);
  return glm::perspective(m_fovy_rad, aspect, near_, far_);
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

  // Point on the near plane in clip space -> view -> world direction from the eye.
  glm::dvec4 view_near = inv_proj * glm::dvec4(ndc_x, ndc_y, -1.0, 1.0);
  if (std::abs(view_near.w) > 1e-12)
    view_near /= view_near.w;

  // Camera is at the origin in view space; use direction through the near-plane point.
  const glm::dvec3 dir_view = glm::normalize(glm::dvec3(view_near));
  const glm::dvec4 dir_world = inv_view * glm::dvec4(dir_view, 0.0);

  origin = eye_ecef();
  dir    = glm::normalize(glm::dvec3(dir_world));
  return true;
}

bool Globe_camera::pick_globe_(const glm::dvec3& origin, const glm::dvec3& dir, glm::dvec3& hit_out)
{
  const double R = geo::c_earth_radius;
  // |o + t d|^2 = R^2 with |d| = 1  =>  t^2 + 2(o.d)t + (o.o - R^2) = 0
  const double b    = glm::dot(origin, dir);
  const double c    = glm::dot(origin, origin) - R * R;
  const double disc = b * b - c;
  if (disc < 0.0)
    return false; // only rotate when the cursor is on the globe

  const double s = std::sqrt(disc);
  double       t = -b - s; // nearer intersection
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
  glm::dvec3 o0, d0, o1, d1;
  if (!unproject_ray_(prev_x, prev_y, viewport_w, viewport_h, o0, d0))
    return;
  if (!unproject_ray_(curr_x, curr_y, viewport_w, viewport_h, o1, d1))
    return;

  glm::dvec3 p0, p1;
  if (!pick_globe_(o0, d0, p0) || !pick_globe_(o1, d1, p1))
    return;

  p0 = glm::normalize(p0);
  p1 = glm::normalize(p1);

  const double cos_angle = std::clamp(glm::dot(p0, p1), -1.0, 1.0);
  if (cos_angle > 0.999999)
    return;

  // Rotation that takes surface point p0 to p1. Apply the inverse to the camera
  // so the grabbed near-side point stays under the cursor.
  const glm::dquat q_globe = glm::rotation(p0, p1);
  m_rotation               = glm::normalize(glm::inverse(q_globe) * m_rotation);
}

void Globe_camera::zoom(double scroll_y)
{
  set_distance(m_distance * std::exp(-scroll_y * 0.15));
}
} // namespace camera
