#include "tile_manifest.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <unordered_set>

#if !defined(__EMSCRIPTEN__)
#include <filesystem>
#include <system_error>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace tiles
{
bool Tile_manifest::to_text(std::string& out) const
{
  std::ostringstream os;
  os << "flightsim-tile-manifest 1\n";
  for (const std::string& url : urls)
  {
    if (!url.empty())
      os << url << "\n";
  }
  out = os.str();
  return true;
}

bool Tile_manifest::from_text(const std::string& text, std::string& error)
{
  std::istringstream is(text);
  std::string        line;
  if (!std::getline(is, line))
  {
    error = "empty tile manifest";
    return false;
  }

  int ver = 0;
  if (std::sscanf(line.c_str(), "flightsim-tile-manifest %d", &ver) != 1 || ver != 1)
  {
    error = "not a flightsim tile manifest (v1)";
    return false;
  }

  std::vector<std::string>        next;
  std::unordered_set<std::string> seen;
  while (std::getline(is, line))
  {
    if (line.empty() || line[0] == '#')
      continue;

    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;

    if (!seen.insert(line).second)
      continue;
    next.push_back(std::move(line));
  }

  urls = std::move(next);
  error.clear();
  return true;
}

std::string Tile_manifest::default_file_path() const
{
#if defined(__EMSCRIPTEN__)
  return "/tmp/camera_path_tiles.txt";
#else
  wchar_t               appdata[MAX_PATH];
  const DWORD           n = GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, MAX_PATH);
  std::filesystem::path dir;
  if (n == 0 || n >= MAX_PATH)
    dir = std::filesystem::temp_directory_path() / "flightsim";
  else
    dir = std::filesystem::path(appdata) / "flightsim";
  return (dir / "camera_path_tiles.txt").string();
#endif
}

bool Tile_manifest::save_file(const std::string& path, std::string& error) const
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

bool Tile_manifest::load_file(const std::string& path, std::string& error)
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
} // namespace tiles
