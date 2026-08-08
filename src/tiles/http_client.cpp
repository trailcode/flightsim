#include "tiles/http_client.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <utility>

#if defined(__EMSCRIPTEN__)
#include <emscripten/fetch.h>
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
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring out(static_cast<std::size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
  return out;
}

Http_response winhttp_get_(const std::string& url)
{
  Http_response resp;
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

  HINTERNET session = WinHttpOpen(L"flightsim/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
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

  DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET req =
      WinHttpOpenRequest(conn, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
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

  DWORD status = 0;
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
} // namespace

Http_client::Http_client()
{
#if !defined(__EMSCRIPTEN__)
  m_thread = new std::thread([this]() { worker_main_(); });
#endif
}

Http_client::~Http_client()
{
  shutdown();
}

void Http_client::shutdown()
{
  if (m_shutdown)
    return;
  m_shutdown = true;

#if !defined(__EMSCRIPTEN__)
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    m_worker_stop = true;
  }
  if (m_thread)
  {
    auto* t = static_cast<std::thread*>(m_thread);
    if (t->joinable())
      t->join();
    delete t;
    m_thread = nullptr;
  }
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

std::uint64_t Http_client::get(const std::string& url, Http_callback callback)
{
  if (m_shutdown)
    return 0;

  const std::uint64_t id = m_next_id++;

#if defined(__EMSCRIPTEN__)
  struct Fetch_ctx
  {
    Http_client*  client = nullptr;
    std::uint64_t id     = 0;
    Http_callback callback;
  };
  auto* ctx      = new Fetch_ctx();
  ctx->client    = this;
  ctx->id        = id;
  ctx->callback  = std::move(callback);

  emscripten_fetch_attr_t attr;
  emscripten_fetch_attr_init(&attr);
  strcpy(attr.requestMethod, "GET");
  attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
  attr.userData   = ctx;
  attr.onsuccess  = [](emscripten_fetch_t* fetch)
  {
    auto*         c = static_cast<Fetch_ctx*>(fetch->userData);
    Http_response resp;
    resp.request_id = c->id;
    resp.status     = fetch->status;
    resp.body.assign(reinterpret_cast<const std::uint8_t*>(fetch->data),
                     reinterpret_cast<const std::uint8_t*>(fetch->data) + fetch->numBytes);
    c->client->enqueue_completion(c->id, std::move(resp), std::move(c->callback));
    delete c;
    emscripten_fetch_close(fetch);
  };
  attr.onerror = [](emscripten_fetch_t* fetch)
  {
    auto*         c = static_cast<Fetch_ctx*>(fetch->userData);
    Http_response resp;
    resp.request_id = c->id;
    resp.status     = fetch->status;
    resp.error      = "emscripten_fetch failed";
    c->client->enqueue_completion(c->id, std::move(resp), std::move(c->callback));
    delete c;
    emscripten_fetch_close(fetch);
  };
  emscripten_fetch(&attr, url.c_str());
#else
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    m_work.push_back(Work_item{id, url, std::move(callback)});
  }
#endif
  return id;
}

void Http_client::poll()
{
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

#if !defined(__EMSCRIPTEN__)
void Http_client::worker_main_()
{
  for (;;)
  {
    Work_item item;
    {
      std::lock_guard<std::mutex> lock(m_work_mutex);
      if (m_worker_stop && m_work.empty())
        return;
      if (!m_work.empty())
      {
        item = std::move(m_work.front());
        m_work.erase(m_work.begin());
      }
    }

    if (item.id == 0)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      continue;
    }

    Http_response resp = winhttp_get_(item.url);
    resp.request_id    = item.id;
    enqueue_completion(item.id, std::move(resp), std::move(item.callback));
  }
}
#endif
} // namespace tiles
