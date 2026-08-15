#include "job_cpu.h"

#include <utility>

namespace tiles
{
Job_cpu::Job_cpu(unsigned workers)
{
  if (workers < c_min_cpu_workers)
    workers = c_min_cpu_workers;
  if (workers > c_max_cpu_workers)
    workers = c_max_cpu_workers;
  m_workers = workers;

#if !defined(__EMSCRIPTEN__)
  m_threads.reserve(m_workers);
  for (unsigned i = 0; i < m_workers; ++i)
    m_threads.emplace_back([this, i]() { worker_main_(i); });
#endif
}

Job_cpu::~Job_cpu()
{
  shutdown();
}

void Job_cpu::bump_epoch()
{
  ++m_epoch;
  if (m_epoch == 0)
    m_epoch = 1;
}

void Job_cpu::run_work_(Job& job)
{
  if (job.work)
    job.work();
}

void Job_cpu::submit(std::function<void()> work, std::function<void()> done)
{
  if (m_shutdown)
    return;

  Job job;
  job.work  = std::move(work);
  job.done  = std::move(done);
  job.epoch = m_epoch;

#if defined(__EMSCRIPTEN__)
  m_queued.push_back(std::move(job));
#else
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    m_work.push_back(std::move(job));
  }
  m_cv.notify_one();
#endif
}

void Job_cpu::poll()
{
#if defined(__EMSCRIPTEN__)
  int budget = 4;
  while (budget > 0 && !m_queued.empty())
  {
    Job job = std::move(m_queued.front());
    m_queued.erase(m_queued.begin());
    run_work_(job);
    if (job.epoch == m_epoch && job.done)
      job.done();
    --budget;
  }
#else
  std::vector<Job> done;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    done.swap(m_completed);
  }
  for (Job& job : done)
  {
    if (job.epoch == m_epoch && job.done)
      job.done();
  }
#endif
}

void Job_cpu::shutdown()
{
  if (m_shutdown)
    return;
  m_shutdown = true;
  bump_epoch();

#if defined(__EMSCRIPTEN__)
  m_queued.clear();
#else
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    m_worker_stop = true;
  }
  m_cv.notify_all();
  for (std::thread& t : m_threads)
  {
    if (t.joinable())
      t.join();
  }
  m_threads.clear();
  m_work.clear();
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_completed.clear();
  }
#endif
}

#if !defined(__EMSCRIPTEN__)
void Job_cpu::worker_main_(unsigned /*index*/)
{
  for (;;)
  {
    Job job;
    {
      std::unique_lock<std::mutex> lock(m_work_mutex);
      m_cv.wait(lock, [this]() { return m_worker_stop || !m_work.empty(); });
      if (m_worker_stop && m_work.empty())
        return;
      if (m_work.empty())
        continue;
      job = std::move(m_work.front());
      m_work.pop_front();
    }

    run_work_(job);

    {
      std::lock_guard<std::mutex> lock(m_mutex);
      m_completed.push_back(std::move(job));
    }
  }
}
#endif
} // namespace tiles
