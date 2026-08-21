#pragma once

#include "globe_camera.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace camera
{
constexpr double c_default_camera_path_interval_s = 0.2;
constexpr double c_min_camera_path_interval_s     = 0.05;
constexpr double c_max_camera_path_interval_s     = 2.0;

struct Path_sample
{
  double     t = 0.0;
  glm::dvec3 eye{0.0};
  glm::dvec3 target{0.0};
  glm::dvec3 up{0.0, 0.0, 1.0};
};

// Timed eye/target/up samples. Record at a wall-clock interval; replay lerps/slerps between them.
class Camera_path
{
 public:
  void   set_interval_s(double s);
  double interval_s() const { return m_interval_s; }

  void clear();
  void start_record(double now_s, const Globe_camera& cam);
  void stop_record();
  bool recording() const { return m_recording; }
  void tick_record(double now_s, const Globe_camera& cam);

  void start_replay();
  void stop_replay();
  bool replaying() const { return m_replaying; }
  // Advances playhead by dt_s. Returns false when the path ends (stays on last sample).
  bool tick_replay(double dt_s, Globe_camera& cam);

  bool sample_at(double t, glm::dvec3& eye, glm::dvec3& target, glm::dvec3& up) const;
  double duration_s() const;
  int    sample_count() const { return static_cast<int>(m_samples.size()); }
  double play_t() const { return m_play_t; }

  bool        to_text(std::string& out) const;
  bool        from_text(const std::string& text, std::string& error);
  std::string default_file_path() const;
  bool        save_file(const std::string& path, std::string& error) const;
  bool        load_file(const std::string& path, std::string& error);

 private:
  void push_sample_(double t, const Globe_camera& cam);

  std::vector<Path_sample> m_samples;
  double                   m_interval_s        = c_default_camera_path_interval_s;
  bool                     m_recording         = false;
  bool                     m_replaying         = false;
  double                   m_record_origin_s   = 0.0;
  double                   m_last_sample_s     = 0.0;
  double                   m_play_t            = 0.0;
};
} // namespace camera
