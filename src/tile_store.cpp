#include "tile_store.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <utility>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#else
#include <filesystem>
#include <system_error>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <sqlite3.h>
#endif

namespace tiles
{
namespace
{
#if defined(__EMSCRIPTEN__)
EM_JS(void, flightsim_store_get, (double id, const char* url, intptr_t store), {
  const u = UTF8ToString(url);
  (async function() {
    try {
      const cache = await caches.open("flightsim-tiles");
      const res = await cache.match(u);
      if (!res) {
        Module._flightsim_store_get_done(store, id, 0);
        return;
      }
      const buf = await res.arrayBuffer();
      const bytes = new Uint8Array(buf);
      if (!Module.flightsimStore)
        Module.flightsimStore = {results: {}};
      Module.flightsimStore.results[id] = bytes;
      Module._flightsim_store_get_done(store, id, 1);
    } catch (err) {
      Module._flightsim_store_get_done(store, id, 0);
    }
  })();
});

EM_JS(int, flightsim_store_result_size, (double id), {
  const st = Module.flightsimStore;
  if (!st || !st.results[id])
    return 0;
  return st.results[id].length;
});

EM_JS(void, flightsim_store_result_copy_and_clear, (double id, uint8_t* dst), {
  const st = Module.flightsimStore;
  if (!st || !st.results[id])
    return;
  const bytes = st.results[id];
  if (bytes && dst)
    HEAPU8.set(bytes, dst);
  delete st.results[id];
});

EM_JS(void, flightsim_store_put, (const char* url, const uint8_t* ptr, int n), {
  const u = UTF8ToString(url);
  const copy = HEAPU8.slice(ptr, ptr + n);
  (async function() {
    try {
      const cache = await caches.open("flightsim-tiles");
      await cache.put(u, new Response(copy, {status: 200, headers: {"Content-Type": "application/octet-stream"}}));
    } catch (err) {
    }
  })();
});
#endif
} // namespace

#if defined(__EMSCRIPTEN__)
extern "C" {
EMSCRIPTEN_KEEPALIVE
void flightsim_store_get_done(intptr_t store_ptr, double id_d, int hit)
{
  auto* store = reinterpret_cast<Tile_store*>(store_ptr);
  if (!store)
    return;
  store->on_get_done_(static_cast<std::uint64_t>(id_d), hit != 0);
}
}
#endif

Tile_store::Tile_store(std::string path)
{
#if defined(__EMSCRIPTEN__)
  (void)path;
#else
  m_path = std::move(path);
  m_thread = std::thread([this]() { worker_main_(); });
#endif
}

Tile_store::~Tile_store()
{
  shutdown();
}

void Tile_store::shutdown()
{
  if (m_shutdown)
    return;
  m_shutdown = true;

#if defined(__EMSCRIPTEN__)
  m_callbacks.clear();
#else
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    m_worker_stop = true;
  }
  m_cv.notify_all();
  if (m_thread.joinable())
    m_thread.join();
#endif
}

std::uint64_t Tile_store::get(const std::string& url, Tile_store_callback callback)
{
  if (m_shutdown)
    return 0;

  const std::uint64_t id = m_next_id++;

#if defined(__EMSCRIPTEN__)
  m_callbacks.emplace(id, std::move(callback));
  flightsim_store_get(static_cast<double>(id), url.c_str(), reinterpret_cast<intptr_t>(this));
#else
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    Work_item                   w;
    w.get = Get_item{id, url, std::move(callback)};
    m_work.push_back(std::move(w));
  }
  m_cv.notify_one();
#endif
  return id;
}

void Tile_store::put(const std::string& url, const std::vector<std::uint8_t>& body)
{
  if (m_shutdown || url.empty() || body.empty())
    return;

#if defined(__EMSCRIPTEN__)
  flightsim_store_put(url.c_str(), body.data(), static_cast<int>(body.size()));
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_bytes += body.size();
    ++m_entries;
  }
#else
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    Work_item                   w;
    w.is_put = true;
    w.put    = Put_item{url, body};
    m_work.push_back(std::move(w));
  }
  m_cv.notify_one();
#endif
}

void Tile_store::cancel(std::uint64_t request_id)
{
  if (request_id == 0 || m_shutdown)
    return;
  std::lock_guard<std::mutex> lock(m_mutex);
  m_cancelled.insert(request_id);
}

void Tile_store::poll()
{
  std::vector<Pending> done;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    done.swap(m_completed);
  }
  for (auto& p : done)
  {
    if (p.callback)
      p.callback(std::move(p.result));
  }
}

Tile_store_stats Tile_store::stats() const
{
  std::lock_guard<std::mutex> lock(m_mutex);
  Tile_store_stats            s;
  s.bytes   = m_bytes;
  s.entries = m_entries;
  return s;
}

void Tile_store::enqueue_completion_(std::uint64_t id, Tile_store_result result, Tile_store_callback callback)
{
  Pending pending;
  pending.id       = id;
  pending.result   = std::move(result);
  pending.callback = std::move(callback);
  std::lock_guard<std::mutex> lock(m_mutex);
  m_completed.push_back(std::move(pending));
}

bool Tile_store::take_cancelled_(std::uint64_t id)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  auto                        it = m_cancelled.find(id);
  if (it == m_cancelled.end())
    return false;
  m_cancelled.erase(it);
  return true;
}

void Tile_store::complete_cancelled_(std::uint64_t id, Tile_store_callback callback)
{
  Tile_store_result r;
  r.request_id = id;
  r.error      = "cancelled";
  enqueue_completion_(id, std::move(r), std::move(callback));
}

#if defined(__EMSCRIPTEN__)
void Tile_store::on_get_done_(std::uint64_t id, bool hit)
{
  if (take_cancelled_(id))
  {
    flightsim_store_result_copy_and_clear(static_cast<double>(id), nullptr);
    m_callbacks.erase(id);
    return;
  }

  Tile_store_callback cb;
  {
    auto it = m_callbacks.find(id);
    if (it == m_callbacks.end())
    {
      flightsim_store_result_copy_and_clear(static_cast<double>(id), nullptr);
      return;
    }
    cb = std::move(it->second);
    m_callbacks.erase(it);
  }

  Tile_store_result r;
  r.request_id = id;
  r.hit        = hit;
  if (hit)
  {
    const int n = flightsim_store_result_size(static_cast<double>(id));
    if (n > 0)
    {
      r.body.resize(static_cast<std::size_t>(n));
      flightsim_store_result_copy_and_clear(static_cast<double>(id), r.body.data());
    }
    else
    {
      flightsim_store_result_copy_and_clear(static_cast<double>(id), nullptr);
      r.hit = false;
    }
  }
  else
    flightsim_store_result_copy_and_clear(static_cast<double>(id), nullptr);

  enqueue_completion_(id, std::move(r), std::move(cb));
}
#endif

#if !defined(__EMSCRIPTEN__)
namespace
{
std::string default_store_path_()
{
  wchar_t appdata[MAX_PATH]{};
  const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, MAX_PATH);
  std::filesystem::path dir;
  if (n == 0 || n >= MAX_PATH)
    dir = std::filesystem::temp_directory_path() / "flightsim";
  else
    dir = std::filesystem::path(appdata) / "flightsim";

  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  const auto u8 = (dir / "tiles.sqlite").u8string();
  return std::string(u8.begin(), u8.end());
}

std::int64_t sqlite_sum_bytes_(sqlite3* db)
{
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db, "SELECT COALESCE(SUM(nbytes),0), COUNT(*) FROM tiles;", -1, &stmt, nullptr) != SQLITE_OK)
    return 0;
  std::int64_t n = 0;
  if (sqlite3_step(stmt) == SQLITE_ROW)
    n = sqlite3_column_int64(stmt, 0);
  sqlite3_finalize(stmt);
  return n;
}

void sqlite_refresh_stats_(sqlite3* db, std::uint64_t& bytes, int& entries)
{
  sqlite3_stmt* stmt = nullptr;
  bytes   = 0;
  entries = 0;
  if (sqlite3_prepare_v2(db, "SELECT COALESCE(SUM(nbytes),0), COUNT(*) FROM tiles;", -1, &stmt, nullptr) != SQLITE_OK)
    return;
  if (sqlite3_step(stmt) == SQLITE_ROW)
  {
    bytes   = static_cast<std::uint64_t>(sqlite3_column_int64(stmt, 0));
    entries = static_cast<int>(sqlite3_column_int64(stmt, 1));
  }
  sqlite3_finalize(stmt);
}

bool sqlite_get_(sqlite3* db, const std::string& url, std::vector<std::uint8_t>& body)
{
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db, "SELECT body FROM tiles WHERE url=?1;", -1, &stmt, nullptr) != SQLITE_OK)
    return false;
  sqlite3_bind_text(stmt, 1, url.c_str(), static_cast<int>(url.size()), SQLITE_TRANSIENT);
  bool hit = false;
  if (sqlite3_step(stmt) == SQLITE_ROW)
  {
    const void* p = sqlite3_column_blob(stmt, 0);
    const int   n = sqlite3_column_bytes(stmt, 0);
    if (p && n > 0)
    {
      const auto* b = static_cast<const std::uint8_t*>(p);
      body.assign(b, b + n);
      hit = true;
    }
  }
  sqlite3_finalize(stmt);

  if (!hit)
    return false;

  sqlite3_stmt* touch = nullptr;
  if (sqlite3_prepare_v2(db, "UPDATE tiles SET last_used=?1 WHERE url=?2;", -1, &touch, nullptr) == SQLITE_OK)
  {
    sqlite3_bind_int64(touch, 1, static_cast<sqlite3_int64>(GetTickCount64()));
    sqlite3_bind_text(touch, 2, url.c_str(), static_cast<int>(url.size()), SQLITE_TRANSIENT);
    sqlite3_step(touch);
    sqlite3_finalize(touch);
  }
  return true;
}

void sqlite_evict_(sqlite3* db, std::int64_t incoming)
{
  std::int64_t total = sqlite_sum_bytes_(db) + incoming;
  sqlite3_stmt* del  = nullptr;
  if (sqlite3_prepare_v2(db, "DELETE FROM tiles WHERE url=(SELECT url FROM tiles ORDER BY last_used ASC LIMIT 1);", -1,
                         &del, nullptr) != SQLITE_OK)
    return;

  while (total > static_cast<std::int64_t>(c_tile_store_max_bytes))
  {
    if (sqlite3_step(del) != SQLITE_DONE)
      break;
    sqlite3_reset(del);
    const std::int64_t now = sqlite_sum_bytes_(db);
    if (now >= total)
      break;
    total = now + incoming;
  }
  sqlite3_finalize(del);
}

void sqlite_put_(sqlite3* db, const std::string& url, const std::vector<std::uint8_t>& body)
{
  sqlite_evict_(db, static_cast<std::int64_t>(body.size()));

  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db,
                         "INSERT OR REPLACE INTO tiles(url, body, last_used, nbytes) VALUES(?1,?2,?3,?4);", -1, &stmt,
                         nullptr) != SQLITE_OK)
    return;
  sqlite3_bind_text(stmt, 1, url.c_str(), static_cast<int>(url.size()), SQLITE_TRANSIENT);
  sqlite3_bind_blob(stmt, 2, body.data(), static_cast<int>(body.size()), SQLITE_TRANSIENT);
  sqlite3_bind_int64(stmt, 3, static_cast<sqlite3_int64>(GetTickCount64()));
  sqlite3_bind_int64(stmt, 4, static_cast<sqlite3_int64>(body.size()));
  sqlite3_step(stmt);
  sqlite3_finalize(stmt);
}

sqlite3* sqlite_open_(const std::string& path)
{
  sqlite3* db = nullptr;
  if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr) !=
      SQLITE_OK)
  {
    if (db)
      sqlite3_close(db);
    return nullptr;
  }
  sqlite3_busy_timeout(db, 250);
  sqlite3_exec(db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
  sqlite3_exec(db, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);
  sqlite3_exec(db,
               "CREATE TABLE IF NOT EXISTS tiles ("
               "url TEXT PRIMARY KEY NOT NULL,"
               "body BLOB NOT NULL,"
               "last_used INTEGER NOT NULL,"
               "nbytes INTEGER NOT NULL);",
               nullptr, nullptr, nullptr);
  sqlite3_exec(db, "CREATE INDEX IF NOT EXISTS tiles_lru ON tiles(last_used);", nullptr, nullptr, nullptr);
  return db;
}
} // namespace

void Tile_store::worker_main_()
{
  std::string path = m_path;
  if (path.empty())
    path = default_store_path_();

  sqlite3* db = sqlite_open_(path);
  {
    std::uint64_t bytes   = 0;
    int           entries = 0;
    if (db)
      sqlite_refresh_stats_(db, bytes, entries);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_bytes   = bytes;
    m_entries = entries;
  }

  for (;;)
  {
    Get_item get;
    Put_item put;
    bool     do_get = false;
    bool     do_put = false;
    {
      std::unique_lock<std::mutex> lock(m_work_mutex);
      m_cv.wait(lock, [this]() { return m_worker_stop || !m_work.empty(); });
      if (m_worker_stop && m_work.empty())
        break;
      if (m_work.empty())
        continue;
      Work_item item = std::move(m_work.front());
      m_work.pop_front();
      if (item.is_put)
      {
        put    = std::move(item.put);
        do_put = true;
      }
      else
      {
        get    = std::move(item.get);
        do_get = true;
      }
    }

    if (do_get)
    {
      if (take_cancelled_(get.id))
      {
        complete_cancelled_(get.id, std::move(get.callback));
        continue;
      }

      Tile_store_result r;
      r.request_id = get.id;
      if (db)
        r.hit = sqlite_get_(db, get.url, r.body);

      if (take_cancelled_(get.id))
      {
        complete_cancelled_(get.id, std::move(get.callback));
        continue;
      }

      enqueue_completion_(get.id, std::move(r), std::move(get.callback));
    }
    else if (do_put)
    {
      if (db)
      {
        sqlite_put_(db, put.url, put.body);
        std::uint64_t bytes   = 0;
        int           entries = 0;
        sqlite_refresh_stats_(db, bytes, entries);
        std::lock_guard<std::mutex> lock(m_mutex);
        m_bytes   = bytes;
        m_entries = entries;
      }
    }
  }

  if (db)
    sqlite3_close(db);
}
#endif
} // namespace tiles
