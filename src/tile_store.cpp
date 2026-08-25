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
    try
    {
      const cache = await caches.open("flightsim-tiles");
      const res   = await   cache.match(u);
      if (!res)
      {
        Module._flightsim_store_get_done(store, id, 0);
        return;
      }
      const buf   = await res.arrayBuffer();
      const bytes = new Uint8Array(buf);
      if (!Module.flightsimStore)
        Module.flightsimStore = {results : {}};
      Module.flightsimStore.results[id] = bytes;
      Module._flightsim_store_get_done(store, id, 1);
    }
    catch (err)
    {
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
  const u    = UTF8ToString(url);
  const copy = HEAPU8.slice(ptr, ptr + n);
  (async function() {
    try
    {
      const cache = await caches.open("flightsim-tiles");
      await cache.put(u, new Response(copy, {status : 200, headers : {"Content-Type" : "application/octet-stream"}}));
    }
    catch (err)
    {
    }
  })();
});

EM_JS(void, flightsim_store_clear, (), {
  (async function() {
    try
    {
      await caches.delete("flightsim-tiles");
    }
    catch (err)
    {
    }
  })();
});
#endif
} // namespace

#if defined(__EMSCRIPTEN__)
extern "C"
{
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
  m_path   = std::move(path);
  m_thread = std::thread([this]() { worker_main_(); });
#endif
}

Tile_store::~Tile_store() { shutdown(); }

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

void Tile_store::set_max_bytes(std::uint64_t n)
{
  if (n < c_tile_store_min_bytes)
    n = c_tile_store_min_bytes;
  else if (n > c_tile_store_cap_bytes)
    n = c_tile_store_cap_bytes;

  m_max_bytes.store(n, std::memory_order_relaxed);
  if (m_shutdown)
    return;

#if !defined(__EMSCRIPTEN__)
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    m_shrink_pending = true;
  }
  m_cv.notify_one();
#endif
}

void Tile_store::clear()
{
  if (m_shutdown)
    return;

#if defined(__EMSCRIPTEN__)
  flightsim_store_clear();
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_bytes   = 0;
    m_entries = 0;
  }
#else
  std::vector<Get_item> dropped;
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    while (!m_gets.empty())
    {
      dropped.push_back(std::move(m_gets.front()));
      m_gets.pop_front();
    }
    m_puts.clear();
    m_clear_pending = true;
  }
  m_cv.notify_one();
  for (Get_item& item : dropped)
    complete_cancelled_(item.id, std::move(item.callback));
#endif
}

std::uint64_t Tile_store::max_bytes() const { return m_max_bytes.load(std::memory_order_relaxed); }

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
    m_gets.push_back(Get_item{id, url, std::move(callback)});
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
    if (m_puts.size() >= c_tile_store_max_queued_puts)
      m_puts.pop_front();
    m_puts.push_back(Put_item{url, body});
  }
  m_cv.notify_one();
#endif
}

void Tile_store::cancel(std::uint64_t request_id)
{
  if (request_id == 0 || m_shutdown)
    return;

#if !defined(__EMSCRIPTEN__)
  Get_item dropped;
  bool     found = false;
  {
    std::lock_guard<std::mutex> lock(m_work_mutex);
    for (auto it = m_gets.begin(); it != m_gets.end(); ++it)
    {
      if (it->id == request_id)
      {
        dropped = std::move(*it);
        m_gets.erase(it);
        found = true;
        break;
      }
    }
  }

  if (found)
  {
    complete_cancelled_(request_id, std::move(dropped.callback));
    return;
  }
#endif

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
  wchar_t               appdata[MAX_PATH]{};
  const DWORD           n = GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, MAX_PATH);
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

void sqlite_refresh_stats_(sqlite3* db, std::uint64_t& bytes, int& entries)
{
  sqlite3_stmt* stmt = nullptr;
  bytes              = 0;
  entries            = 0;
  if (sqlite3_prepare_v2(db, "SELECT COALESCE(SUM(nbytes),0), COUNT(*) FROM tiles;", -1, &stmt, nullptr) != SQLITE_OK)
    return;
  if (sqlite3_step(stmt) == SQLITE_ROW)
  {
    bytes   = static_cast<std::uint64_t>(sqlite3_column_int64(stmt, 0));
    entries = static_cast<int>(sqlite3_column_int64(stmt, 1));
  }
  sqlite3_finalize(stmt);
}

struct Sqlite_conn
{
  sqlite3*      db     = nullptr;
  sqlite3_stmt* get    = nullptr;
  sqlite3_stmt* del    = nullptr;
  sqlite3_stmt* evict  = nullptr;
  sqlite3_stmt* insert = nullptr;
};

void sqlite_conn_close_(Sqlite_conn& c)
{
  sqlite3_finalize(c.get);
  sqlite3_finalize(c.del);
  sqlite3_finalize(c.evict);
  sqlite3_finalize(c.insert);
  c.get    = nullptr;
  c.del    = nullptr;
  c.evict  = nullptr;
  c.insert = nullptr;
  if (c.db)
  {
    sqlite3_close(c.db);
    c.db = nullptr;
  }
}

void sqlite_apply_delete_row_(sqlite3_stmt* stmt, std::uint64_t& bytes, int& entries)
{
  const sqlite3_int64 n = sqlite3_column_int64(stmt, 0);
  if (n > 0 && bytes >= static_cast<std::uint64_t>(n))
    bytes -= static_cast<std::uint64_t>(n);
  else
    bytes = 0;
  if (entries > 0)
    --entries;
}

bool sqlite_step_delete_(sqlite3_stmt* stmt, std::uint64_t& bytes, int& entries)
{
  if (sqlite3_step(stmt) != SQLITE_ROW)
    return false;

  sqlite_apply_delete_row_(stmt, bytes, entries);
  return true;
}

bool sqlite_get_(Sqlite_conn& c, const std::string& url, std::vector<std::uint8_t>& body)
{
  if (!c.get)
    return false;

  sqlite3_reset(c.get);
  sqlite3_bind_text(c.get, 1, url.c_str(), static_cast<int>(url.size()), SQLITE_TRANSIENT);
  if (sqlite3_step(c.get) != SQLITE_ROW)
    return false;

  const void* p = sqlite3_column_blob(c.get, 0);
  const int   n = sqlite3_column_bytes(c.get, 0);
  if (!p || n <= 0)
    return false;

  const auto* b = static_cast<const std::uint8_t*>(p);
  body.assign(b, b + n);
  return true;
}

void sqlite_evict_to_fit_(Sqlite_conn& c, std::uint64_t cap, std::uint64_t incoming, std::uint64_t& bytes, int& entries)
{
  if (!c.evict)
    return;

  while (bytes + incoming > cap)
  {
    sqlite3_reset(c.evict);
    if (!sqlite_step_delete_(c.evict, bytes, entries))
      break;
  }
}

void sqlite_put_(Sqlite_conn& c, const std::string& url, const std::vector<std::uint8_t>& body, std::uint64_t cap,
                 std::uint64_t& bytes, int& entries)
{
  if (!c.db || !c.del || !c.evict || !c.insert || body.empty())
    return;

  sqlite3_reset(c.del);
  sqlite3_bind_text(c.del, 1, url.c_str(), static_cast<int>(url.size()), SQLITE_TRANSIENT);
  sqlite_step_delete_(c.del, bytes, entries);

  sqlite_evict_to_fit_(c, cap, body.size(), bytes, entries);

  sqlite3_reset(c.insert);
  sqlite3_bind_text(c.insert, 1, url.c_str(), static_cast<int>(url.size()), SQLITE_TRANSIENT);
  sqlite3_bind_blob(c.insert, 2, body.data(), static_cast<int>(body.size()), SQLITE_TRANSIENT);
  sqlite3_bind_int64(c.insert, 3, static_cast<sqlite3_int64>(GetTickCount64()));
  sqlite3_bind_int64(c.insert, 4, static_cast<sqlite3_int64>(body.size()));
  if (sqlite3_step(c.insert) != SQLITE_DONE)
    return;

  bytes += static_cast<std::uint64_t>(body.size());
  ++entries;
}

void sqlite_clear_all_(Sqlite_conn& c, std::uint64_t& bytes, int& entries)
{
  if (!c.db)
    return;

  sqlite3_exec(c.db, "DELETE FROM tiles;", nullptr, nullptr, nullptr);
  bytes   = 0;
  entries = 0;
}

bool sqlite_conn_open_(const std::string& path, Sqlite_conn& c)
{
  if (sqlite3_open_v2(path.c_str(), &c.db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr) !=
      SQLITE_OK)
  {
    sqlite_conn_close_(c);
    return false;
  }

  sqlite3_busy_timeout(c.db, 250);
  sqlite3_exec(c.db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
  sqlite3_exec(c.db, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);
  sqlite3_exec(c.db, "PRAGMA temp_store=MEMORY;", nullptr, nullptr, nullptr);
  sqlite3_exec(c.db, "PRAGMA cache_size=-65536;", nullptr, nullptr, nullptr);
  sqlite3_exec(c.db, "PRAGMA mmap_size=268435456;", nullptr, nullptr, nullptr);
  sqlite3_exec(c.db,
               "CREATE TABLE IF NOT EXISTS tiles ("
               "url TEXT PRIMARY KEY NOT NULL,"
               "body BLOB NOT NULL,"
               "last_used INTEGER NOT NULL,"
               "nbytes INTEGER NOT NULL);",
               nullptr, nullptr, nullptr);
  sqlite3_exec(c.db, "CREATE INDEX IF NOT EXISTS tiles_lru ON tiles(last_used);", nullptr, nullptr, nullptr);

  const int rc_get   = sqlite3_prepare_v2(c.db, "SELECT body FROM tiles WHERE url=?1;", -1, &c.get, nullptr);
  const int rc_del   = sqlite3_prepare_v2(c.db, "DELETE FROM tiles WHERE url=?1 RETURNING nbytes;", -1, &c.del, nullptr);
  const int rc_evict = sqlite3_prepare_v2(
      c.db, "DELETE FROM tiles WHERE url=(SELECT url FROM tiles ORDER BY last_used ASC LIMIT 1) RETURNING nbytes;", -1,
      &c.evict, nullptr);
  const int rc_ins =
      sqlite3_prepare_v2(c.db, "INSERT INTO tiles(url, body, last_used, nbytes) VALUES(?1,?2,?3,?4);", -1, &c.insert, nullptr);
  if (rc_get != SQLITE_OK || rc_del != SQLITE_OK || rc_evict != SQLITE_OK || rc_ins != SQLITE_OK)
  {
    sqlite_conn_close_(c);
    return false;
  }
  else
    return true;
}
} // namespace

void Tile_store::worker_main_()
{
  std::string path = m_path;
  if (path.empty())
    path = default_store_path_();

  Sqlite_conn conn;
  sqlite_conn_open_(path, conn);
  {
    std::uint64_t bytes   = 0;
    int           entries = 0;
    if (conn.db)
      sqlite_refresh_stats_(conn.db, bytes, entries);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_bytes   = bytes;
    m_entries = entries;
  }

  auto write_put = [this, &conn](const Put_item& item)
  {
    std::uint64_t bytes   = 0;
    int           entries = 0;
    {
      std::lock_guard<std::mutex> lock(m_mutex);
      bytes   = m_bytes;
      entries = m_entries;
    }
    sqlite_put_(conn, item.url, item.body, m_max_bytes.load(std::memory_order_relaxed), bytes, entries);
    {
      std::lock_guard<std::mutex> lock(m_mutex);
      m_bytes   = bytes;
      m_entries = entries;
    }
  };

  for (;;)
  {
    Get_item get;
    Put_item put;
    Put_item coalesced;
    bool     do_get         = false;
    bool     do_put         = false;
    bool     do_shrink      = false;
    bool     do_clear       = false;
    bool     have_coalesced = false;
    {
      std::unique_lock<std::mutex> lock(m_work_mutex);
      m_cv.wait(lock, [this]() {
        return m_worker_stop || !m_gets.empty() || !m_puts.empty() || m_shrink_pending || m_clear_pending;
      });
      if (m_worker_stop && m_gets.empty() && m_puts.empty())
        break;
      if (m_clear_pending)
      {
        m_clear_pending = false;
        m_puts.clear();
        do_clear        = true;
      }
      if (m_shrink_pending)
      {
        m_shrink_pending = false;
        do_shrink        = true;
      }
      if (!do_clear && !m_gets.empty())
      {
        get = std::move(m_gets.front());
        m_gets.pop_front();
        do_get = true;
        for (auto it = m_puts.begin(); it != m_puts.end();)
        {
          if (it->url == get.url)
          {
            coalesced      = std::move(*it);
            have_coalesced = true;
            it             = m_puts.erase(it);
          }
          else
            ++it;
        }
      }
      else if (!m_puts.empty())
      {
        put = std::move(m_puts.front());
        m_puts.pop_front();
        do_put = true;
      }
    }

    if (do_clear)
    {
      std::uint64_t bytes   = 0;
      int           entries = 0;
      sqlite_clear_all_(conn, bytes, entries);
      {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_bytes   = bytes;
        m_entries = entries;
      }
    }
    else if (do_shrink)
    {
      std::uint64_t bytes   = 0;
      int           entries = 0;
      {
        std::lock_guard<std::mutex> lock(m_mutex);
        bytes   = m_bytes;
        entries = m_entries;
      }
      sqlite_evict_to_fit_(conn, m_max_bytes.load(std::memory_order_relaxed), 0, bytes, entries);
      {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_bytes   = bytes;
        m_entries = entries;
      }
    }

    if (do_get)
    {
      if (have_coalesced)
        write_put(coalesced);

      if (take_cancelled_(get.id))
      {
        complete_cancelled_(get.id, std::move(get.callback));
        continue;
      }

      Tile_store_result r;
      r.request_id = get.id;
      r.hit        = sqlite_get_(conn, get.url, r.body);

      if (take_cancelled_(get.id))
      {
        complete_cancelled_(get.id, std::move(get.callback));
        continue;
      }

      enqueue_completion_(get.id, std::move(r), std::move(get.callback));
    }
    else if (do_put)
      write_put(put);
  }

  sqlite_conn_close_(conn);
}
#endif
} // namespace tiles
