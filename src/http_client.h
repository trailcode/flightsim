#pragma once

#include "config_download.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#if !defined(__EMSCRIPTEN__)
#include <condition_variable>
#include <thread>
#endif

namespace tiles
{
struct Http_response
{
  int                       status = 0;
  std::vector<std::uint8_t> body;
  std::string               error;
  std::uint64_t             request_id = 0;
};

using Http_callback = std::function<void(Http_response)>;

// Async GET with a resizable concurrency pool (see config_download.h).
// Completions run on the thread that calls poll() (main/render thread).
// Native: std::thread pool. WASM: Web Workers + fetch (no pthreads).
// cancel(id) marks a queued job; when a worker pulls it, the download is skipped.
class Http_client
{
 public:
  Http_client();
  ~Http_client();

  Http_client(const Http_client&)            = delete;
  Http_client& operator=(const Http_client&) = delete;

  std::uint64_t get(const std::string& url, Http_callback callback);
  void          cancel(std::uint64_t request_id); // No-op if 0 / unknown / already finished.
  void          poll();
  void          shutdown();

  unsigned max_concurrent_downloads() const { return m_max_concurrent; }
  // Clamp to [c_min, c_max] in config_download.h. Native extra threads park; WASM idle extras terminate.
  void set_max_concurrent_downloads(unsigned n);

  // Used by platform backends to deliver completions (thread-safe).
  void enqueue_completion(std::uint64_t id, Http_response response, Http_callback callback);

#if defined(__EMSCRIPTEN__)
  // Called from JS when a fetch Worker finishes (main thread).
  void on_worker_done_(int slot, std::uint64_t id, int status, bool ok);
#endif

 private:
  struct Pending
  {
    std::uint64_t id = 0;
    Http_response response;
    Http_callback callback;
  };

  struct Work_item
  {
    std::uint64_t id = 0;
    std::string   url;
    Http_callback callback;
  };

  bool take_cancelled_(std::uint64_t id);
  void complete_cancelled_(std::uint64_t id, Http_callback callback);

  std::mutex                        m_mutex;
  std::vector<Pending>              m_completed;
  std::unordered_set<std::uint64_t> m_cancelled;
  std::uint64_t                     m_next_id        = 1;
  bool                              m_shutdown       = false;
  unsigned                          m_max_concurrent = c_default_concurrent_tile_downloads;

#if defined(__EMSCRIPTEN__)
  void pump_wasm_();

  std::deque<Work_item>                            m_queued;
  std::unordered_map<std::uint64_t, Http_callback> m_callbacks;
#else
  void worker_main_(unsigned index);

  std::mutex               m_work_mutex;
  std::condition_variable  m_cv;
  std::deque<Work_item>    m_work;
  std::vector<std::thread> m_threads;
  bool                     m_worker_stop = false;
#endif
};
} // namespace tiles
