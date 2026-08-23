#include "camera_path.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

#if !defined(__EMSCRIPTEN__)
#include <filesystem>
#include <system_error>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace camera
{
namespace
{
glm::dvec3 slerp_dir_(const glm::dvec3& a_in, const glm::dvec3& b_in, double u)
{
  const double la = glm::length(a_in);
  const double lb = glm::length(b_in);
  if (la < 1e-12 || lb < 1e-12)
    return glm::mix(a_in, b_in, u);

  const glm::dvec3 a = a_in / la;
  const glm::dvec3 b = b_in / lb;
  const double     d = std::clamp(glm::dot(a, b), -1.0, 1.0);
  if (d > 0.9995)
    return glm::normalize(glm::mix(a, b, u));

  const double omega = std::acos(d);
  const double s     = std::sin(omega);
  if (s < 1e-12)
    return a;

  return (std::sin((1.0 - u) * omega) * a + std::sin(u * omega) * b) / s;
}

glm::dvec3 interp_pos_(const glm::dvec3& a, const glm::dvec3& b, double u)
{
  const double     ra  = glm::length(a);
  const double     rb  = glm::length(b);
  const double     r   = ra * (1.0 - u) + rb * u;
  const glm::dvec3 dir = slerp_dir_(a, b, u);
  if (glm::length(dir) < 1e-12)
    return glm::mix(a, b, u);
  else
    return dir * r;
}
} // namespace

void Camera_path::set_interval_s(double s)
{
  if (s < c_min_camera_path_interval_s)
    m_interval_s = c_min_camera_path_interval_s;
  else if (s > c_max_camera_path_interval_s)
    m_interval_s = c_max_camera_path_interval_s;
  else
    m_interval_s = s;
}

void Camera_path::clear()
{
  stop_record();
  stop_replay();
  m_samples.clear();
}

void Camera_path::push_sample_(double t, const Globe_camera& cam)
{
  Path_sample s;
  s.t      = t;
  s.eye    = cam.eye_ecef();
  s.target = cam.target_ecef();
  s.up     = cam.up_ecef();
  m_samples.push_back(s);
}

void Camera_path::start_record(double now_s, const Globe_camera& cam)
{
  stop_replay();
  m_samples.clear();
  m_recording       = true;
  m_record_origin_s = now_s;
  m_last_sample_s   = now_s;
  push_sample_(0.0, cam);
}

void Camera_path::stop_record() { m_recording = false; }

void Camera_path::tick_record(double now_s, const Globe_camera& cam)
{
  if (!m_recording)
    return;

  if (now_s - m_last_sample_s < m_interval_s)
    return;

  m_last_sample_s = now_s;
  push_sample_(now_s - m_record_origin_s, cam);
}

void Camera_path::start_replay()
{
  if (m_samples.empty())
    return;

  stop_record();
  m_replaying = true;
  m_play_t    = 0.0;
}

void Camera_path::stop_replay() { m_replaying = false; }

bool Camera_path::tick_replay(double dt_s, Globe_camera& cam)
{
  if (!m_replaying || m_samples.empty())
    return false;

  if (dt_s > 0.0)
    m_play_t += dt_s;

  glm::dvec3 eye, target, up;
  sample_at(m_play_t, eye, target, up);
  cam.set_pose(eye, target, up);

  if (m_play_t >= duration_s())
  {
    m_replaying = false;
    return false;
  }
  else
    return true;
}

bool Camera_path::sample_at(double t, glm::dvec3& eye, glm::dvec3& target, glm::dvec3& up) const
{
  if (m_samples.empty())
    return false;

  if (t <= m_samples.front().t)
  {
    eye    = m_samples.front().eye;
    target = m_samples.front().target;
    up     = m_samples.front().up;
    return true;
  }

  if (t >= m_samples.back().t)
  {
    eye    = m_samples.back().eye;
    target = m_samples.back().target;
    up     = m_samples.back().up;
    return true;
  }

  std::size_t i = 0;
  while (i + 1 < m_samples.size() && m_samples[i + 1].t < t)
    ++i;

  const Path_sample& a  = m_samples[i];
  const Path_sample& b  = m_samples[i + 1];
  const double       dt = b.t - a.t;
  const double       u  = (dt > 1e-12) ? std::clamp((t - a.t) / dt, 0.0, 1.0) : 0.0;

  eye    = interp_pos_(a.eye, b.eye, u);
  target = interp_pos_(a.target, b.target, u);
  up     = slerp_dir_(a.up, b.up, u);
  if (glm::length(up) < 1e-12)
    up = a.up;

  return true;
}

double Camera_path::duration_s() const
{
  if (m_samples.empty())
    return 0.0;
  else
    return m_samples.back().t;
}

bool Camera_path::to_text(std::string& out) const
{
  std::ostringstream os;
  os.precision(17);
  os << "flightsim-camera-path 1\n";
  os << "interval " << m_interval_s << "\n";
  for (const Path_sample& s : m_samples)
  {
    os << s.t << " " << s.eye.x << " " << s.eye.y << " " << s.eye.z << " " << s.target.x << " " << s.target.y << " "
       << s.target.z << " " << s.up.x << " " << s.up.y << " " << s.up.z << "\n";
  }
  out = os.str();
  return true;
}

bool Camera_path::from_text(const std::string& text, std::string& error)
{
  std::istringstream is(text);
  std::string        line;
  if (!std::getline(is, line))
  {
    error = "empty camera path";
    return false;
  }

  int ver = 0;
  if (std::sscanf(line.c_str(), "flightsim-camera-path %d", &ver) != 1 || ver != 1)
  {
    error = "not a flightsim camera path (v1)";
    return false;
  }

  std::vector<Path_sample> next;
  double                   interval = m_interval_s;
  while (std::getline(is, line))
  {
    if (line.empty() || line[0] == '#')
      continue;

    double iv = 0.0;
    if (std::sscanf(line.c_str(), "interval %lf", &iv) == 1)
    {
      interval = iv;
      continue;
    }

    Path_sample s;
    if (std::sscanf(line.c_str(), "%lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", &s.t, &s.eye.x, &s.eye.y, &s.eye.z, &s.target.x,
                    &s.target.y, &s.target.z, &s.up.x, &s.up.y, &s.up.z) != 10)
    {
      error = "bad camera path sample line";
      return false;
    }
    next.push_back(s);
  }

  stop_record();
  stop_replay();
  m_samples = std::move(next);
  set_interval_s(interval);
  error.clear();
  return true;
}

std::string Camera_path::default_file_path() const
{
#if defined(__EMSCRIPTEN__)
  return "/tmp/camera_path.txt";
#else
  wchar_t               appdata[MAX_PATH];
  const DWORD           n = GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, MAX_PATH);
  std::filesystem::path dir;
  if (n == 0 || n >= MAX_PATH)
    dir = std::filesystem::temp_directory_path() / "flightsim";
  else
    dir = std::filesystem::path(appdata) / "flightsim";
  return (dir / "camera_path.txt").string();
#endif
}

bool Camera_path::save_file(const std::string& path, std::string& error) const
{
  std::string text;
  to_text(text);

#if !defined(__EMSCRIPTEN__)
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
#endif

  std::ofstream out(path, std::ios::binary);
  if (!out)
  {
    error = "could not write " + path;
    return false;
  }
  out << text;
  if (!out)
  {
    error = "could not write " + path;
    return false;
  }

  error.clear();
  return true;
}

bool Camera_path::load_file(const std::string& path, std::string& error)
{
  std::ifstream in(path, std::ios::binary);
  if (!in)
  {
    error = "could not read " + path;
    return false;
  }
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return from_text(text, error);
}
} // namespace camera
