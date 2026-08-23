#include "http_client.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <utility>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#else
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#endif

namespace tiles
{
namespace
{
#if !defined(__EMSCRIPTEN__)
std::wstring utf8_to_wide_(const std::string& s)
{
  if (s.empty())
    return {};
  const int    n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring out(static_cast<std::size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
  return out;
}

Http_response winhttp_get_(const std::string& url)
{
  Http_response  resp;
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t host[256]{};
  wchar_t path[2048]{};
  uc.lpszHostName     = host;
  uc.dwHostNameLength = 256;
  uc.lpszUrlPath      = path;
  uc.dwUrlPathLength  = 2048;

  const std::wstring wurl = utf8_to_wide_(url);
  if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc))
  {
    resp.error = "WinHttpCrackUrl failed";
    return resp;
  }

  HINTERNET session =
      WinHttpOpen(L"flightsim/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session)
  {
    resp.error = "WinHttpOpen failed";
    return resp;
  }

  const INTERNET_PORT port = uc.nPort ? uc.nPort : (uc.nScheme == INTERNET_SCHEME_HTTPS ? 443 : 80);
  HINTERNET           conn = WinHttpConnect(session, host, port, 0);
  if (!conn)
  {
    resp.error = "WinHttpConnect failed";
    WinHttpCloseHandle(session);
    return resp;
  }

  DWORD     flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET req   = WinHttpOpenRequest(conn, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  if (!req)
  {
    resp.error = "WinHttpOpenRequest failed";
    WinHttpCloseHandle(conn);
    WinHttpCloseHandle(session);
    return resp;
  }

  if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(req, nullptr))
  {
    resp.error = "WinHttp request failed";
    WinHttpCloseHandle(req);
    WinHttpCloseHandle(conn);
    WinHttpCloseHandle(session);
    return resp;
  }

  DWORD status      = 0;
  DWORD status_size = sizeof(status);
  WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status,
                      &status_size, WINHTTP_NO_HEADER_INDEX);
  resp.status = static_cast<int>(status);

  for (;;)
  {
    DWORD avail = 0;
    if (!WinHttpQueryDataAvailable(req, &avail))
    {
      resp.error = "WinHttpQueryDataAvailable failed";
      break;
    }
    if (avail == 0)
      break;
    const std::size_t old = resp.body.size();
    resp.body.resize(old + avail);
    DWORD read = 0;
    if (!WinHttpReadData(req, resp.body.data() + old, avail, &read))
    {
      resp.error = "WinHttpReadData failed";
      resp.body.resize(old);
      break;
    }
    resp.body.resize(old + read);
  }

  WinHttpCloseHandle(req);
  WinHttpCloseHandle(conn);
  WinHttpCloseHandle(session);
  return resp;
}
#endif

#if defined(__EMSCRIPTEN__)
// Blob Web Workers that fetch URLs (no pthreads / SharedArrayBuffer).
// EM_JS bodies are JavaScript: use + to join strings (C++ adjacent "" "" is invalid JS).
EM_JS(void, flightsim_http_workers_init, (int n, intptr_t client), {
  // A blob: URL worker's own `self.location` is the blob URL, not this page - fetches issued from
  // inside it would otherwise carry a blob:/missing Referer, which looks bot-like and is one of
  // OSM's documented tile-block triggers (see https://wiki.openstreetmap.org/wiki/Blocked). Capture
  // the real page URL here (main-thread `location`) and bake it into the worker's fetch() calls via
  // the `referrer` option so tile servers see a real, valid Referer identifying this app/page.
  const pageReferrer = JSON.stringify(location.href);
  const code         = "self.onmessage=async(e)=>{" + "const{id,url,slot}=e.data;" + "try{" +
               "const res=await fetch(url,{credentials:'omit',referrer:" + pageReferrer + "});" + "const status=res.status;" +
               "const buf=await res.arrayBuffer();" + "self.postMessage({id,slot,status,ok:true,buf},[buf]);" + "}catch(err){" +
               "self.postMessage({id,slot,status:0,ok:false,error:String(err)});" + "}" + "};";
  const blob = new Blob([code],
                        {
                          type:
                            "application/javascript"
                        });
  const workerUrl = URL.createObjectURL(blob);
  if (!Module.flightsimHttp)
    Module.flightsimHttp = {};
  const st           = Module.flightsimHttp;
  st.client          = client;
  st.workerUrl       = workerUrl;
  st.desired         = n;
  st.workers         = [];
  st.free            = [];
  st.results         = {};
  st.onWorkerMessage = function(ev)
  {
    const d        = ev.data;
    const slot     = d.slot | 0;
    const status   = d.status | 0;
    const ok       = d.ok ? 1 : 0;
    const id       = d.id;
    st.results[id] = {status : status, ok : ok, bytes : (ok && d.buf) ? new Uint8Array(d.buf) : null};
    if (slot >= st.desired)
    {
      if (st.workers[slot])
      {
        st.workers[slot].terminate();
        st.workers[slot] = null;
      }
    }
    else
    {
      st.free.push(slot);
    }
    Module._flightsim_http_worker_done(st.client, slot, id, status, ok);
  };
  for (let i = 0; i < n; ++i)
  {
    const w     = new Worker(workerUrl);
    w.onmessage = st.onWorkerMessage;
    st.workers.push(w);
    st.free.push(i);
  }
});

EM_JS(void, flightsim_http_workers_set_count, (int n), {
  const st = Module.flightsimHttp;
  if (!st || !st.workerUrl)
    return;
  st.desired = n;
  for (let i = 0; i < n; ++i)
  {
    if (!st.workers[i])
    {
      const w       = new Worker(st.workerUrl);
      w.onmessage   = st.onWorkerMessage;
      st.workers[i] = w;
      st.free.push(i);
    }
  }
  const newFree = [];
  for (let k = 0; k < st.free.length; ++k)
  {
    const slot = st.free[k];
    if (slot < n)
      newFree.push(slot);
    else if (st.workers[slot])
    {
      st.workers[slot].terminate();
      st.workers[slot] = null;
    }
  }
  st.free = newFree;
});

EM_JS(int, flightsim_http_worker_try_start, (double id, const char* url), {
  const st = Module.flightsimHttp;
  if (!st || !st.free.length)
    return 0;
  const slot = st.free.pop();
  st.workers[slot].postMessage({id : id, url : UTF8ToString(url), slot : slot});
  return 1;
});

EM_JS(int, flightsim_http_result_size, (double id), {
  const st = Module.flightsimHttp;
  if (!st || !st.results[id] || !st.results[id].bytes)
    return 0;
  return st.results[id].bytes.length;
});

EM_JS(void, flightsim_http_result_copy_and_clear, (double id, uint8_t* dst), {
  const st = Module.flightsimHttp;
  if (!st || !st.results[id])
    return;
  const bytes = st.results[id].bytes;
  if (bytes && dst)
    HEAPU8.set(bytes, dst);
  delete st.results[id];
});

EM_JS(void, flightsim_http_workers_shutdown, (), {
  const st = Module.flightsimHttp;
  if (!st)
    return;
  for (let i = 0; i < st.workers.length; ++i)
  {
    if (st.workers[i])
      st.workers[i].terminate();
  }
  st.workers = [];
  st.free    = [];
  st.results = {};
  if (st.workerUrl)
    URL.revokeObjectURL(st.workerUrl);
  st.workerUrl = null;
});
#endif
} // namespace

#if defined(__EMSCRIPTEN__)
extern "C"
{
  EMSCRIPTEN_KEEPALIVE
  void flightsim_http_worker_done(intptr_t client_ptr, int slot, double id_d, int status, int ok)
  {
    auto* client = reinterpret_cast<Http_client*>(client_ptr);
    if (!client)
      return;
    client->on_worker_done_(slot, static_cast<std::uint64_t>(id_d), status, ok != 0);
  }
}
#endif

Http_client::Http_client()
{
#if defined(__EMSCRIPTEN__)
  flightsim_http_workers_init(static_cast<int>(m_max_concurrent), reinterpret_cast<intptr_t>(this));
#else
  m_threads.reserve(m_max_concurrent);
  for (unsigned i = 0; i < m_max_concurrent; ++i)
    m_threads.emplace_back([this, i]() { worker_main_(i); });
#endif
}

Http_client::~Http_client() { shutdown(); }

void Http_client::set_max_concurrent_downloads(unsigned n)
{
  if (n < c_min_concurrent_tile_downloads)
    n = c_min_concurrent_tile_downloads;
  else if (n > c_max_concurrent_tile_downloads)
    n = c_max_concurrent_tile_downloads;

  if (m_shutdown)
    return;

  if (n == m_max_concurrent)
    return;

#if defined(__EMSCRIPTEN__)
  m_max_concurrent = n;
  flightsim_http_workers_set_count(static_cast<int>(n));
#else
  if (n > m_threads.size())
  {
    m_threads.reserve(n);
    {
      std::lock_guard<std::mutex> lock(m_work_mutex);
      m_max_concurrent = n;
    }
    const unsigned old = static_cast<unsigned>(m_threads.size());
    for (unsigned i = old; i < n; ++i)
      m_threads.emplace_back([this, i]() { worker_main_(i); });
  }
  else
  {
    {
      std::lock_guard<std::mutex> lock(m_work_mutex);
      m_max_concurrent = n;
    }
    m_cv.notify_all();
  }
#endif
}

void Http_client::shutdown()
{
  if (m_shutdown)
    return;
  m_shutdown = true;

#if defined(__EMSCRIPTEN__)
  flightsim_http_workers_shutdown();
  m_queued.clear();
  m_callbacks.clear();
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
#endif
}

void Http_client::enqueue_completion(std::uint64_t id, Http_response response, Http_callback callback)
{
  Pending pending;
  pending.id       = id;
  pending.response = std::move(response);
  pending.callback = std::move(callback);
  std::lock_guard<std::mutex> lock(m_mutex);
  m_completed.push_back(std::move(pending));
}

void Http_client::cancel(std::uint64_t request_id)
{
  if (request_id == 0 || m_shutdown)
    return;
  std::lock_guard<std::mutex> lock(m_mutex);
  m_cancelled.insert(request_id);
}

bool Http_client::take_cancelled_(std::uint64_t id)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  auto                        it = m_cancelled.find(id);
  if (it == m_cancelled.end())
    return false;
  m_cancelled.erase(it);
  return true;
}

void Http_client::complete_cancelled_(std::uint64_t id, Http_callback callback)
{
  Http_response resp;
  resp.request_id = id;
  resp.error      = "cancelled";
  enqueue_completion(id, std::move(resp), std::move(callback));
}

std::uint64_t Http_client::get(const std::string& url, Http_callback callback)
{
  if (m_shutdown)
    return 0;

  const std::uint64_t id = m_next_id++;

#if defined(__EMSCRIPTEN__)
  m_callbacks.emplace(id, std::move(callback));
  m_queued.push_back(Work_item{id, url, {}});
  pump_wasm_();
#else
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    m_work.push_back(Work_item{id, url, std::move(callback)});
  }
  m_cv.notify_one();
#endif
  return id;
}

void Http_client::poll()
{
#if defined(__EMSCRIPTEN__)
  if (!m_shutdown)
    pump_wasm_();
#endif

  std::vector<Pending> done;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    done.swap(m_completed);
  }
  for (auto& p : done)
  {
    if (p.callback)
      p.callback(std::move(p.response));
  }
}

#if defined(__EMSCRIPTEN__)
void Http_client::pump_wasm_()
{
  while (!m_queued.empty())
  {
    Work_item item = std::move(m_queued.front());
    m_queued.pop_front();

    if (take_cancelled_(item.id))
    {
      Http_callback cb;
      auto          it = m_callbacks.find(item.id);
      if (it != m_callbacks.end())
      {
        cb = std::move(it->second);
        m_callbacks.erase(it);
      }
      complete_cancelled_(item.id, std::move(cb));
      continue;
    }

    if (!flightsim_http_worker_try_start(static_cast<double>(item.id), item.url.c_str()))
    {
      m_queued.push_front(std::move(item));
      break;
    }
  }
}

void Http_client::on_worker_done_(int /*slot*/, std::uint64_t id, int status, bool ok)
{
  // In-flight cancel: drop result, skip callback (cache entry already removed).
  if (take_cancelled_(id))
  {
    flightsim_http_result_copy_and_clear(static_cast<double>(id), nullptr);
    m_callbacks.erase(id);
    pump_wasm_();
    return;
  }

  Http_callback cb;
  {
    auto it = m_callbacks.find(id);
    if (it == m_callbacks.end())
    {
      flightsim_http_result_copy_and_clear(static_cast<double>(id), nullptr);
      pump_wasm_();
      return;
    }
    cb = std::move(it->second);
    m_callbacks.erase(it);
  }

  Http_response resp;
  resp.request_id = id;
  resp.status     = status;
  if (ok)
  {
    const int n = flightsim_http_result_size(static_cast<double>(id));
    if (n > 0)
    {
      resp.body.resize(static_cast<std::size_t>(n));
      flightsim_http_result_copy_and_clear(static_cast<double>(id), resp.body.data());
    }
    else
    {
      flightsim_http_result_copy_and_clear(static_cast<double>(id), nullptr);
    }
  }
  else
  {
    flightsim_http_result_copy_and_clear(static_cast<double>(id), nullptr);
    resp.error = "worker fetch failed";
  }

  enqueue_completion(id, std::move(resp), std::move(cb));
  pump_wasm_();
}
#endif

#if !defined(__EMSCRIPTEN__)
void Http_client::worker_main_(unsigned index)
{
  for (;;)
  {
    Work_item item;
    {
      std::unique_lock<std::mutex> lock(m_work_mutex);
      m_cv.wait(lock, [this, index]() { return m_worker_stop || (index < m_max_concurrent && !m_work.empty()); });
      if (m_worker_stop && (m_work.empty() || index >= m_max_concurrent))
        return;
      if (index >= m_max_concurrent || m_work.empty())
        continue;
      item = std::move(m_work.front());
      m_work.pop_front();
    }

    if (take_cancelled_(item.id))
    {
      complete_cancelled_(item.id, std::move(item.callback));
      continue;
    }

    Http_response resp = winhttp_get_(item.url);
    resp.request_id    = item.id;

    // Cancelled while in flight: discard body, still complete so the cache can drop the entry.
    if (take_cancelled_(item.id))
    {
      complete_cancelled_(item.id, std::move(item.callback));
      continue;
    }

    enqueue_completion(item.id, std::move(resp), std::move(item.callback));
  }
}
#endif
} // namespace tiles
