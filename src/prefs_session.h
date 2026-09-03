#pragma once

#include <glm/glm.hpp>

#include <string>

namespace ui
{
constexpr int c_session_min_window_w = 320;
constexpr int c_session_min_window_h = 240;

// GLFW client rect (native) plus ECEF camera pose. Written on exit; read on start.
struct Session_prefs
{
  int  window_x   = 0;
  int  window_y   = 0;
  int  window_w   = 1280;
  int  window_h   = 800;
  bool maximized  = false;
  bool has_window = false;

  glm::dvec3 eye{0.0};
  glm::dvec3 target{0.0};
  glm::dvec3 up{0.0, 0.0, 1.0};
  bool       has_pose = false;
};

void        clamp_session_prefs(Session_prefs& p);
bool        session_prefs_to_text(const Session_prefs& p, std::string& out);
bool        session_prefs_from_text(const std::string& text, Session_prefs& p, std::string& error);
std::string session_prefs_default_path();
std::string session_prefs_imgui_path();
bool        session_prefs_save(const Session_prefs& p, std::string& error);
bool        session_prefs_load(Session_prefs& p, std::string& error);
} // namespace ui
