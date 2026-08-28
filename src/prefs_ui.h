#pragma once

#include <string>

namespace ui
{
constexpr float c_ui_alpha_min      = 0.20f;
constexpr float c_ui_alpha_max      = 1.00f;
constexpr float c_ui_fill_min       = 0.00f;
constexpr float c_ui_fill_max       = 1.00f;
constexpr float c_ui_rounding_max   = 16.0f;
constexpr float c_ui_frame_pad_max  = 16.0f;
constexpr float c_ui_hist_alpha_min = 0.05f;

struct Ui_prefs
{
  float ui_alpha    = 1.00f;
  float window_fill = 0.94f;
  float rounding    = 0.00f;
  float frame_pad   = 4.00f;
  bool  hist_pretty  = false;
  bool  hist_overlay = false;
  float hist_alpha   = 0.55f;
  float hist_smooth = 0.00f;
};

void        clamp_ui_prefs(Ui_prefs& p);
bool        ui_prefs_to_text(const Ui_prefs& p, std::string& out);
bool        ui_prefs_from_text(const std::string& text, Ui_prefs& p, std::string& error);
std::string ui_prefs_default_path();
bool        ui_prefs_save(const Ui_prefs& p, std::string& error);
bool        ui_prefs_load(Ui_prefs& p, std::string& error);
} // namespace ui
