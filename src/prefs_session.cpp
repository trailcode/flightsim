#include "prefs_session.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <cstdlib>
#else
#include <filesystem>
#include <system_error>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#if defined(__EMSCRIPTEN__)
EM_JS(char*, flightsim_session_prefs_ls_get, (), {
  var s = localStorage.getItem("flightsim-session-prefs");
  if (!s)
    s = "";
  var n = lengthBytesUTF8(s) + 1;
  var p = _malloc(n);
  stringToUTF8(s, p, n);
  return p;
});

EM_JS(void, flightsim_session_prefs_ls_set, (const char* text),
      { localStorage.setItem("flightsim-session-prefs", UTF8ToString(text)); });
#endif

namespace ui
{
namespace
{
#if !defined(__EMSCRIPTEN__)
std::filesystem::path session_dir_()
{
  wchar_t     appdata[MAX_PATH]{};
  const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, MAX_PATH);
  if (n == 0 || n >= MAX_PATH)
    return std::filesystem::temp_directory_path() / "flightsim";
  else
    return std::filesystem::path(appdata) / "flightsim";
}
#endif

void fmt_vec3_(std::ostringstream& os, const char* key, const glm::dvec3& v)
{
  char buf[160];
  std::snprintf(buf, sizeof(buf), "%.17g %.17g %.17g", v.x, v.y, v.z);
  os << key << ' ' << buf << '\n';
}
} // namespace

void clamp_session_prefs(Session_prefs& p)
{
  if (p.window_w < c_session_min_window_w)
    p.window_w = c_session_min_window_w;
  if (p.window_h < c_session_min_window_h)
    p.window_h = c_session_min_window_h;

  const double up_len = glm::length(p.up);
  if (up_len < 1e-12)
    p.up = glm::dvec3(0.0, 0.0, 1.0);
}

bool session_prefs_to_text(const Session_prefs& p, std::string& out)
{
  Session_prefs c = p;
  clamp_session_prefs(c);
  std::ostringstream os;
  os << "flightsim-session-prefs 1\n";
  os << "window_x " << c.window_x << "\n";
  os << "window_y " << c.window_y << "\n";
  os << "window_w " << c.window_w << "\n";
  os << "window_h " << c.window_h << "\n";
  os << "maximized " << (c.maximized ? 1 : 0) << "\n";
  fmt_vec3_(os, "eye", c.eye);
  fmt_vec3_(os, "target", c.target);
  fmt_vec3_(os, "up", c.up);
  out = os.str();
  return true;
}

bool session_prefs_from_text(const std::string& text, Session_prefs& p, std::string& error)
{
  std::istringstream is(text);
  std::string        line;
  if (!std::getline(is, line))
  {
    error = "empty session prefs";
    return false;
  }

  int ver = 0;
  if (std::sscanf(line.c_str(), "flightsim-session-prefs %d", &ver) != 1 || ver != 1)
  {
    error = "not flightsim session prefs (v1)";
    return false;
  }

  Session_prefs next;
  bool          got_w = false;
  bool          got_h = false;
  bool          got_eye = false;
  bool          got_target = false;
  bool          got_up = false;
  while (std::getline(is, line))
  {
    if (line.empty() || line[0] == '#')
      continue;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;

    int    iv = 0;
    double x = 0.0, y = 0.0, z = 0.0;
    if (std::sscanf(line.c_str(), "window_x %d", &iv) == 1)
      next.window_x = iv;
    else if (std::sscanf(line.c_str(), "window_y %d", &iv) == 1)
      next.window_y = iv;
    else if (std::sscanf(line.c_str(), "window_w %d", &iv) == 1)
    {
      next.window_w = iv;
      got_w         = true;
    }
    else if (std::sscanf(line.c_str(), "window_h %d", &iv) == 1)
    {
      next.window_h = iv;
      got_h         = true;
    }
    else if (std::sscanf(line.c_str(), "maximized %d", &iv) == 1)
      next.maximized = iv != 0;
    else if (std::sscanf(line.c_str(), "eye %lf %lf %lf", &x, &y, &z) == 3)
    {
      next.eye = glm::dvec3(x, y, z);
      got_eye  = true;
    }
    else if (std::sscanf(line.c_str(), "target %lf %lf %lf", &x, &y, &z) == 3)
    {
      next.target = glm::dvec3(x, y, z);
      got_target  = true;
    }
    else if (std::sscanf(line.c_str(), "up %lf %lf %lf", &x, &y, &z) == 3)
    {
      next.up = glm::dvec3(x, y, z);
      got_up  = true;
    }
  }

  next.has_window = got_w && got_h;
  next.has_pose   = got_eye && got_target && got_up;
  clamp_session_prefs(next);
  p = next;
  error.clear();
  return true;
}

std::string session_prefs_default_path()
{
#if defined(__EMSCRIPTEN__)
  return "localStorage:flightsim-session-prefs";
#else
  return (session_dir_() / "session_prefs.txt").string();
#endif
}

std::string session_prefs_imgui_path()
{
#if defined(__EMSCRIPTEN__)
  return "localStorage:flightsim-imgui-ini";
#else
  return (session_dir_() / "imgui.ini").string();
#endif
}

bool session_prefs_save(const Session_prefs& p, std::string& error)
{
  std::string text;
  session_prefs_to_text(p, text);

#if defined(__EMSCRIPTEN__)
  flightsim_session_prefs_ls_set(text.c_str());
  error.clear();
  return true;
#else
  const std::string path = session_prefs_default_path();
  std::error_code   ec;
  std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
  std::ofstream out(path, std::ios::binary);
  if (!out)
  {
    error = "could not write " + path;
    return false;
  }
  out << text;
  error.clear();
  return true;
#endif
}

bool session_prefs_load(Session_prefs& p, std::string& error)
{
#if defined(__EMSCRIPTEN__)
  char* raw = flightsim_session_prefs_ls_get();
  if (raw == nullptr)
  {
    error = "no session prefs";
    return false;
  }
  const std::string text(raw);
  std::free(raw);
  if (text.empty())
  {
    error = "no session prefs";
    return false;
  }
  return session_prefs_from_text(text, p, error);
#else
  const std::string path = session_prefs_default_path();
  std::ifstream     in(path, std::ios::binary);
  if (!in)
  {
    error = "could not read " + path;
    return false;
  }
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return session_prefs_from_text(text, p, error);
#endif
}
} // namespace ui
