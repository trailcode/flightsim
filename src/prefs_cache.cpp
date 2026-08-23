#include "prefs_cache.h"

#include "globe_renderer.h"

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
EM_JS(char*, flightsim_cache_prefs_ls_get, (), {
  var s = localStorage.getItem("flightsim-cache-prefs");
  if (!s)
    s = "";
  var n = lengthBytesUTF8(s) + 1;
  var p = _malloc(n);
  stringToUTF8(s, p, n);
  return p;
});

EM_JS(void, flightsim_cache_prefs_ls_set, (const char* text),
      { localStorage.setItem("flightsim-cache-prefs", UTF8ToString(text)); });
#endif

namespace tiles
{

void clamp_cache_prefs(Cache_prefs& p)
{
  if (p.workers < c_min_concurrent_tile_downloads)
    p.workers = c_min_concurrent_tile_downloads;
  else if (p.workers > c_max_concurrent_tile_downloads)
    p.workers = c_max_concurrent_tile_downloads;

  if (p.gpu_uploads < globe::c_min_gpu_uploads_per_frame)
    p.gpu_uploads = globe::c_min_gpu_uploads_per_frame;
  else if (p.gpu_uploads > globe::c_max_gpu_uploads_per_frame)
    p.gpu_uploads = globe::c_max_gpu_uploads_per_frame;

  p.disk_bytes = tile_store_gb_to_bytes(tile_store_bytes_to_gb(p.disk_bytes));
}

bool cache_prefs_to_text(const Cache_prefs& p, std::string& out)
{
  Cache_prefs c = p;
  clamp_cache_prefs(c);
  std::ostringstream os;
  os << "flightsim-cache-prefs 1\n";
  os << "totals " << (c.totals ? 1 : 0) << "\n";
  os << "hide_ram " << (c.hide_ram ? 1 : 0) << "\n";
  os << "disk " << (c.disk ? 1 : 0) << "\n";
  char gb[64];
  std::snprintf(gb, sizeof(gb), "%.6f", tile_store_bytes_to_gb(c.disk_bytes));
  os << "disk_gb " << gb << "\n";
  os << "workers " << c.workers << "\n";
  os << "gpu_uploads " << c.gpu_uploads << "\n";
  out = os.str();
  return true;
}

bool cache_prefs_from_text(const std::string& text, Cache_prefs& p, std::string& error)
{
  std::istringstream is(text);
  std::string        line;
  if (!std::getline(is, line))
  {
    error = "empty cache prefs";
    return false;
  }

  int ver = 0;
  if (std::sscanf(line.c_str(), "flightsim-cache-prefs %d", &ver) != 1 || ver != 1)
  {
    error = "not flightsim cache prefs (v1)";
    return false;
  }

  Cache_prefs next;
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
    if (std::sscanf(line.c_str(), "totals %d", &iv) == 1)
      next.totals = iv != 0;
    else if (std::sscanf(line.c_str(), "hide_ram %d", &iv) == 1)
      next.hide_ram = iv != 0;
    else if (std::sscanf(line.c_str(), "disk %d", &iv) == 1)
      next.disk = iv != 0;
    else if (std::sscanf(line.c_str(), "disk_gb %lf", &dv) == 1)
      next.disk_bytes = tile_store_gb_to_bytes(dv);
    else if (std::sscanf(line.c_str(), "workers %d", &iv) == 1)
      next.workers = static_cast<unsigned>(iv < 0 ? 0 : iv);
    else if (std::sscanf(line.c_str(), "gpu_uploads %d", &iv) == 1)
      next.gpu_uploads = iv;
  }

  clamp_cache_prefs(next);
  p = next;
  error.clear();
  return true;
}

std::string cache_prefs_default_path()
{
#if defined(__EMSCRIPTEN__)
  return "localStorage:flightsim-cache-prefs";
#else
  wchar_t               appdata[MAX_PATH]{};
  const DWORD           n = GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, MAX_PATH);
  std::filesystem::path dir;
  if (n == 0 || n >= MAX_PATH)
    dir = std::filesystem::temp_directory_path() / "flightsim";
  else
    dir = std::filesystem::path(appdata) / "flightsim";
  return (dir / "cache_prefs.txt").string();
#endif
}

bool cache_prefs_save(const Cache_prefs& p, std::string& error)
{
  std::string text;
  cache_prefs_to_text(p, text);

#if defined(__EMSCRIPTEN__)
  flightsim_cache_prefs_ls_set(text.c_str());
  error.clear();
  return true;
#else
  const std::string path = cache_prefs_default_path();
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

bool cache_prefs_load(Cache_prefs& p, std::string& error)
{
#if defined(__EMSCRIPTEN__)
  char* raw = flightsim_cache_prefs_ls_get();
  if (raw == nullptr)
  {
    error = "no cache prefs";
    return false;
  }
  const std::string text(raw);
  std::free(raw);
  if (text.empty())
  {
    error = "no cache prefs";
    return false;
  }
  return cache_prefs_from_text(text, p, error);
#else
  const std::string path = cache_prefs_default_path();
  std::ifstream     in(path, std::ios::binary);
  if (!in)
  {
    error = "could not read " + path;
    return false;
  }
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return cache_prefs_from_text(text, p, error);
#endif
}
} // namespace tiles
