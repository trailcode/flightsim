#include "prefs_ui.h"

#include "hist_viewport.h"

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
EM_JS(char*, flightsim_ui_prefs_ls_get, (), {
  var s = localStorage.getItem("flightsim-ui-prefs");
  if (!s)
    s = "";
  var n = lengthBytesUTF8(s) + 1;
  var p = _malloc(n);
  stringToUTF8(s, p, n);
  return p;
});

EM_JS(void, flightsim_ui_prefs_ls_set, (const char* text),
      { localStorage.setItem("flightsim-ui-prefs", UTF8ToString(text)); });
#endif

namespace ui
{
namespace
{
float clamp_range_(float v, float lo, float hi)
{
  if (v < lo)
    return lo;
  else if (v > hi)
    return hi;
  else
    return v;
}
} // namespace

void clamp_ui_prefs(Ui_prefs& p)
{
  p.ui_alpha    = clamp_range_(p.ui_alpha, c_ui_alpha_min, c_ui_alpha_max);
  p.window_fill = clamp_range_(p.window_fill, c_ui_fill_min, c_ui_fill_max);
  p.rounding    = clamp_range_(p.rounding, 0.0f, c_ui_rounding_max);
  p.frame_pad   = clamp_range_(p.frame_pad, 0.0f, c_ui_frame_pad_max);
  p.hist_alpha  = clamp_range_(p.hist_alpha, c_ui_hist_alpha_min, 1.0f);
  p.hist_smooth = clamp_range_(p.hist_smooth, 0.0f, hist::c_hist_smooth_max);
}

bool ui_prefs_to_text(const Ui_prefs& p, std::string& out)
{
  Ui_prefs c = p;
  clamp_ui_prefs(c);
  std::ostringstream os;
  os << "flightsim-ui-prefs 1\n";
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%.6f", static_cast<double>(c.ui_alpha));
  os << "ui_alpha " << buf << "\n";
  std::snprintf(buf, sizeof(buf), "%.6f", static_cast<double>(c.window_fill));
  os << "window_fill " << buf << "\n";
  std::snprintf(buf, sizeof(buf), "%.6f", static_cast<double>(c.rounding));
  os << "rounding " << buf << "\n";
  std::snprintf(buf, sizeof(buf), "%.6f", static_cast<double>(c.frame_pad));
  os << "frame_pad " << buf << "\n";
  os << "hist_pretty " << (c.hist_pretty ? 1 : 0) << "\n";
  os << "hist_overlay " << (c.hist_overlay ? 1 : 0) << "\n";
  std::snprintf(buf, sizeof(buf), "%.6f", static_cast<double>(c.hist_alpha));
  os << "hist_alpha " << buf << "\n";
  std::snprintf(buf, sizeof(buf), "%.6f", static_cast<double>(c.hist_smooth));
  os << "hist_smooth " << buf << "\n";
  out = os.str();
  return true;
}

bool ui_prefs_from_text(const std::string& text, Ui_prefs& p, std::string& error)
{
  std::istringstream is(text);
  std::string        line;
  if (!std::getline(is, line))
  {
    error = "empty ui prefs";
    return false;
  }

  int ver = 0;
  if (std::sscanf(line.c_str(), "flightsim-ui-prefs %d", &ver) != 1 || ver != 1)
  {
    error = "not flightsim ui prefs (v1)";
    return false;
  }

  Ui_prefs next;
  bool     overlay_set = false;
  while (std::getline(is, line))
  {
    if (line.empty() || line[0] == '#')
      continue;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;

    int    iv = 0;
    double dv = 0.0;
    if (std::sscanf(line.c_str(), "ui_alpha %lf", &dv) == 1)
      next.ui_alpha = static_cast<float>(dv);
    else if (std::sscanf(line.c_str(), "window_fill %lf", &dv) == 1)
      next.window_fill = static_cast<float>(dv);
    else if (std::sscanf(line.c_str(), "rounding %lf", &dv) == 1)
      next.rounding = static_cast<float>(dv);
    else if (std::sscanf(line.c_str(), "frame_pad %lf", &dv) == 1)
      next.frame_pad = static_cast<float>(dv);
    else if (std::sscanf(line.c_str(), "hist_pretty %d", &iv) == 1)
      next.hist_pretty = iv != 0;
    else if (std::sscanf(line.c_str(), "hist_overlay %d", &iv) == 1)
    {
      next.hist_overlay = iv != 0;
      overlay_set       = true;
    }
    else if (std::sscanf(line.c_str(), "hist_alpha %lf", &dv) == 1)
      next.hist_alpha = static_cast<float>(dv);
    else if (std::sscanf(line.c_str(), "hist_smooth %lf", &dv) == 1)
      next.hist_smooth = static_cast<float>(dv);
  }

  if (!overlay_set)
    next.hist_overlay = next.hist_pretty;

  clamp_ui_prefs(next);
  p = next;
  error.clear();
  return true;
}

std::string ui_prefs_default_path()
{
#if defined(__EMSCRIPTEN__)
  return "localStorage:flightsim-ui-prefs";
#else
  wchar_t               appdata[MAX_PATH]{};
  const DWORD           n = GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, MAX_PATH);
  std::filesystem::path dir;
  if (n == 0 || n >= MAX_PATH)
    dir = std::filesystem::temp_directory_path() / "flightsim";
  else
    dir = std::filesystem::path(appdata) / "flightsim";
  return (dir / "ui_prefs.txt").string();
#endif
}

bool ui_prefs_save(const Ui_prefs& p, std::string& error)
{
  std::string text;
  ui_prefs_to_text(p, text);

#if defined(__EMSCRIPTEN__)
  flightsim_ui_prefs_ls_set(text.c_str());
  error.clear();
  return true;
#else
  const std::string path = ui_prefs_default_path();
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

bool ui_prefs_load(Ui_prefs& p, std::string& error)
{
#if defined(__EMSCRIPTEN__)
  char* raw = flightsim_ui_prefs_ls_get();
  if (raw == nullptr)
  {
    error = "no ui prefs";
    return false;
  }
  const std::string text(raw);
  std::free(raw);
  if (text.empty())
  {
    error = "no ui prefs";
    return false;
  }
  return ui_prefs_from_text(text, p, error);
#else
  const std::string path = ui_prefs_default_path();
  std::ifstream     in(path, std::ios::binary);
  if (!in)
  {
    error = "could not read " + path;
    return false;
  }
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return ui_prefs_from_text(text, p, error);
#endif
}
} // namespace ui
