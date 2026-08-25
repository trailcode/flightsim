#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#if !defined(__EMSCRIPTEN__)
#include <condition_variable>
#include <deque>
#include <thread>
#endif

namespace tiles
{
// Native SQLite LRU cap (binary GB, 1024^3). WASM uses the browser origin quota.
constexpr std::uint64_t c_tile_store_bytes_per_gb = 1024ull * 1024ull * 1024ull;
constexpr std::uint64_t c_tile_store_min_bytes    = 1;
constexpr std::uint64_t c_tile_store_ui_min_bytes = c_tile_store_bytes_per_gb / 20ull; // 0.05 GB
constexpr std::uint64_t c_tile_store_max_bytes    = 2ull * c_tile_store_bytes_per_gb;  // default
constexpr std::uint64_t c_tile_store_cap_bytes    = 64ull * c_tile_store_bytes_per_gb;

inline double tile_store_bytes_to_gb(std::uint64_t bytes)
{
  return static_cast<double>(bytes) / static_cast<double>(c_tile_store_bytes_per_gb);
}

inline std::uint64_t tile_store_gb_to_bytes(double gb)
{
  if (!(gb > 0.0))
    return c_tile_store_ui_min_bytes;

  const double scaled = gb * static_cast<double>(c_tile_store_bytes_per_gb);
  if (scaled >= static_cast<double>(c_tile_store_cap_bytes))
    return c_tile_store_cap_bytes;
  else
  {
    const auto n = static_cast<std::uint64_t>(scaled + 0.5);
    if (n < c_tile_store_ui_min_bytes)
      return c_tile_store_ui_min_bytes;
    else
      return n;
  }
}

// Max pending native puts. Oldest writes are dropped so the IO thread is not buried
// behind writeback while visible tiles wait on gets.
constexpr std::size_t c_tile_store_max_queued_puts = 64;

struct Tile_store_result
{
  bool                      hit = false;
  std::vector<std::uint8_t> body;
  std::string               error;
  std::uint64_t             request_id = 0;
};

using Tile_store_callback = std::function<void(Tile_store_result)>;

struct Tile_store_stats
{
  std::uint64_t bytes   = 0;
  int           entries = 0;
};

// Persistent tile bodies keyed by URL. Completions run on the poll() thread.
// Native: SQLite. WASM: Cache Storage. Puts are fire-and-forget.
class Tile_store
{
 public:
  // Empty path: native %LOCALAPPDATA%/flightsim/tiles.sqlite (or temp fallback).
  // ":memory:" is an in-process SQLite DB for tests. WASM ignores the path.
  explicit Tile_store(std::string path = {});
  ~Tile_store();

  Tile_store(const Tile_store&)            = delete;
  Tile_store& operator=(const Tile_store&) = delete;

  std::uint64_t    get(const std::string& url, Tile_store_callback callback);
  void             put(const std::string& url, const std::vector<std::uint8_t>& body);
  void             cancel(std::uint64_t request_id);
  void             poll();
  void             shutdown();
  // Drop every stored body (native SQLite table / WASM Cache Storage). In-flight gets are cancelled.
  void             clear();
  void             set_max_bytes(std::uint64_t n);
  std::uint64_t    max_bytes() const;
  Tile_store_stats stats() const;

#if defined(__EMSCRIPTEN__)
  void on_get_done_(std::uint64_t id, bool hit);
#endif

 private:
  struct Pending
  {
    std::uint64_t       id = 0;
    Tile_store_result   result;
    Tile_store_callback callback;
  };

  struct Get_item
  {
    std::uint64_t       id = 0;
    std::string         url;
    Tile_store_callback callback;
  };

  void enqueue_completion_(std::uint64_t id, Tile_store_result result, Tile_store_callback callback);
  bool take_cancelled_(std::uint64_t id);
  void complete_cancelled_(std::uint64_t id, Tile_store_callback callback);

  mutable std::mutex                m_mutex;
  std::vector<Pending>              m_completed;
  std::unordered_set<std::uint64_t> m_cancelled;
  std::uint64_t                     m_next_id  = 1;
  bool                              m_shutdown = false;
  std::uint64_t                     m_bytes    = 0;
  int                               m_entries  = 0;
  std::atomic<std::uint64_t>        m_max_bytes{c_tile_store_max_bytes};

#if defined(__EMSCRIPTEN__)
  std::unordered_map<std::uint64_t, Tile_store_callback> m_callbacks;
#else
  struct Put_item
  {
    std::string               url;
    std::vector<std::uint8_t> body;
  };

  void worker_main_();

  std::string             m_path;
  std::mutex              m_work_mutex;
  std::condition_variable m_cv;
  std::deque<Get_item>    m_gets;
  std::deque<Put_item>    m_puts;
  std::thread             m_thread;
  bool                    m_worker_stop    = false;
  bool                    m_shrink_pending = false;
  bool                    m_clear_pending  = false;
#endif
};
} // namespace tiles
