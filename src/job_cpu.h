#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

#if !defined(__EMSCRIPTEN__)
#include <condition_variable>
#include <deque>
#include <thread>
#endif

namespace tiles
{
constexpr unsigned c_default_cpu_workers = 4;
constexpr unsigned c_min_cpu_workers     = 1;
constexpr unsigned c_max_cpu_workers     = 8;

// CPU work queue. `work` runs on a worker (native) or during poll (WASM).
// `done` always runs on the thread that calls poll() / destructor.
class Job_cpu
{
 public:
  explicit Job_cpu(unsigned workers = c_default_cpu_workers);
  ~Job_cpu();

  Job_cpu(const Job_cpu&)            = delete;
  Job_cpu& operator=(const Job_cpu&) = delete;

  void submit(std::function<void()> work, std::function<void()> done);
  void poll();
  void shutdown();

  // In-flight `done` callbacks with a stale epoch are skipped (see bump_epoch).
  void          bump_epoch();
  std::uint64_t epoch() const { return m_epoch; }

 private:
  struct Job
  {
    std::function<void()> work;
    std::function<void()> done;
    std::uint64_t         epoch = 0;
  };

  void run_work_(Job& job);

#if !defined(__EMSCRIPTEN__)
  void worker_main_(unsigned index);
#endif

  std::mutex         m_mutex;
  std::vector<Job>   m_completed;
  std::uint64_t      m_epoch    = 1;
  bool               m_shutdown = false;
  unsigned           m_workers  = c_default_cpu_workers;

#if defined(__EMSCRIPTEN__)
  std::vector<Job> m_queued;
#else
  std::mutex               m_work_mutex;
  std::condition_variable  m_cv;
  std::deque<Job>          m_work;
  std::vector<std::thread> m_threads;
  bool                     m_worker_stop = false;
#endif
};
} // namespace tiles
