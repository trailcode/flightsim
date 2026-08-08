#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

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

// Async GET. Completions are delivered on the thread that calls poll().
class Http_client
{
 public:
  Http_client();
  ~Http_client();

  Http_client(const Http_client&)            = delete;
  Http_client& operator=(const Http_client&) = delete;

  std::uint64_t get(const std::string& url, Http_callback callback);
  void          poll();
  void          shutdown();

  // Used by platform backends to deliver completions (thread-safe).
  void enqueue_completion(std::uint64_t id, Http_response response, Http_callback callback);

 private:
  struct Pending
  {
    std::uint64_t id = 0;
    Http_response response;
    Http_callback callback;
  };

  std::mutex           m_mutex;
  std::vector<Pending> m_completed;
  std::uint64_t        m_next_id  = 1;
  bool                 m_shutdown = false;

#if !defined(__EMSCRIPTEN__)
  struct Work_item
  {
    std::uint64_t id = 0;
    std::string   url;
    Http_callback callback;
  };
  void                   worker_main_();
  std::mutex             m_work_mutex;
  std::vector<Work_item> m_work;
  void*                  m_thread      = nullptr; // std::thread*
  bool                   m_worker_stop = false;
#endif
};
} // namespace tiles
