#include "basemap_config.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <utility>

namespace tiles
{
namespace
{
// Minimal recursive-descent JSON reader, scoped to this one config file's needs (flat objects,
// arrays, strings, numbers). Not a general-purpose JSON library.
struct Json_value
{
  enum class Type
  {
    Null,
    Bool,
    Number,
    String,
    Array,
    Object
  };

  Type                                            type = Type::Null;
  bool                                            b    = false;
  double                                          num  = 0.0;
  std::string                                     str;
  std::vector<Json_value>                         arr;
  std::vector<std::pair<std::string, Json_value>> obj;

  const Json_value* find(const std::string& key) const
  {
    for (const auto& kv : obj)
      if (kv.first == key)
        return &kv.second;
    return nullptr;
  }
};

class Json_parser
{
 public:
  explicit Json_parser(const std::string& text)
      : m_text(text)
  {
  }

  bool parse(Json_value& out, std::string& error) { return parse_value_(out, error); }

 private:
  void skip_ws_()
  {
    while (m_pos < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_pos])))
      ++m_pos;
  }

  bool at_end_() const { return m_pos >= m_text.size(); }
  char peek_() const { return at_end_() ? '\0' : m_text[m_pos]; }

  bool expect_(char c, std::string& error)
  {
    skip_ws_();
    if (at_end_() || m_text[m_pos] != c)
    {
      error = std::string("expected '") + c + "' at offset " + std::to_string(m_pos);
      return false;
    }
    ++m_pos;
    return true;
  }

  bool parse_value_(Json_value& out, std::string& error)
  {
    skip_ws_();
    if (at_end_())
    {
      error = "unexpected end of input";
      return false;
    }
    switch (m_text[m_pos])
    {
    case '{':
      return parse_object_(out, error);
    case '[':
      return parse_array_(out, error);
    case '"':
      return parse_string_(out, error);
    case 't':
    case 'f':
      return parse_bool_(out, error);
    case 'n':
      return parse_null_(out, error);
    default:
      return parse_number_(out, error);
    }
  }

  bool parse_object_(Json_value& out, std::string& error)
  {
    out      = {};
    out.type = Json_value::Type::Object;
    if (!expect_('{', error))
      return false;
    skip_ws_();
    if (peek_() == '}')
    {
      ++m_pos;
      return true;
    }
    while (true)
    {
      skip_ws_();
      Json_value key;
      if (!parse_string_(key, error))
        return false;
      if (!expect_(':', error))
        return false;
      Json_value value;
      if (!parse_value_(value, error))
        return false;
      out.obj.emplace_back(std::move(key.str), std::move(value));
      skip_ws_();
      if (peek_() != ',')
        break;
      ++m_pos;
    }
    return expect_('}', error);
  }

  bool parse_array_(Json_value& out, std::string& error)
  {
    out      = {};
    out.type = Json_value::Type::Array;
    if (!expect_('[', error))
      return false;
    skip_ws_();
    if (peek_() == ']')
    {
      ++m_pos;
      return true;
    }
    while (true)
    {
      Json_value value;
      if (!parse_value_(value, error))
        return false;
      out.arr.push_back(std::move(value));
      skip_ws_();
      if (peek_() != ',')
        break;
      ++m_pos;
    }
    return expect_(']', error);
  }

  bool parse_string_(Json_value& out, std::string& error)
  {
    out      = {};
    out.type = Json_value::Type::String;
    if (!expect_('"', error))
      return false;
    std::string s;
    while (!at_end_() && m_text[m_pos] != '"')
    {
      char c = m_text[m_pos++];
      if (c != '\\' || at_end_())
      {
        s += c;
        continue;
      }
      const char esc = m_text[m_pos++];
      switch (esc)
      {
      case 'n':
        s += '\n';
        break;
      case 't':
        s += '\t';
        break;
      case 'r':
        s += '\r';
        break;
      case '"':
        s += '"';
        break;
      case '\\':
        s += '\\';
        break;
      case '/':
        s += '/';
        break;
      default:
        s += esc;
        break;
      }
    }
    if (at_end_())
    {
      error = "unterminated string";
      return false;
    }
    ++m_pos; // closing quote
    out.str = std::move(s);
    return true;
  }

  bool parse_bool_(Json_value& out, std::string& error)
  {
    out      = {};
    out.type = Json_value::Type::Bool;
    if (m_text.compare(m_pos, 4, "true") == 0)
    {
      out.b = true;
      m_pos += 4;
      return true;
    }
    if (m_text.compare(m_pos, 5, "false") == 0)
    {
      out.b = false;
      m_pos += 5;
      return true;
    }
    error = "invalid literal at offset " + std::to_string(m_pos);
    return false;
  }

  bool parse_null_(Json_value& out, std::string& error)
  {
    out      = {};
    out.type = Json_value::Type::Null;
    if (m_text.compare(m_pos, 4, "null") == 0)
    {
      m_pos += 4;
      return true;
    }
    error = "invalid literal at offset " + std::to_string(m_pos);
    return false;
  }

  bool parse_number_(Json_value& out, std::string& error)
  {
    out                     = {};
    out.type                = Json_value::Type::Number;
    const std::size_t start = m_pos;
    if (peek_() == '-')
      ++m_pos;
    while (!at_end_() && (std::isdigit(static_cast<unsigned char>(m_text[m_pos])) || m_text[m_pos] == '.' ||
                          m_text[m_pos] == 'e' || m_text[m_pos] == 'E' || m_text[m_pos] == '+' || m_text[m_pos] == '-'))
      ++m_pos;
    if (m_pos == start)
    {
      error = "invalid number at offset " + std::to_string(m_pos);
      return false;
    }
    out.num = std::strtod(m_text.substr(start, m_pos - start).c_str(), nullptr);
    return true;
  }

  const std::string& m_text;
  std::size_t        m_pos = 0;
};

std::string json_string_(const Json_value& obj, const char* key, const std::string& fallback = {})
{
  const Json_value* v = obj.find(key);
  return (v && v->type == Json_value::Type::String) ? v->str : fallback;
}
} // namespace

bool load_basemap_config(const std::string& path, std::vector<Basemap_def>& out, std::string& error)
{
  std::ifstream file(path, std::ios::binary);
  if (!file)
  {
    error = "cannot open " + path;
    return false;
  }

  std::ostringstream ss;
  ss << file.rdbuf();
  const std::string text = ss.str();

  Json_value  root;
  Json_parser parser(text);
  if (!parser.parse(root, error))
    return false;

  const Json_value* basemaps = root.find("basemaps");
  if (!basemaps || basemaps->type != Json_value::Type::Array)
  {
    error = "missing 'basemaps' array";
    return false;
  }

  std::vector<Basemap_def> parsed;
  for (const Json_value& item : basemaps->arr)
  {
    if (item.type != Json_value::Type::Object)
      continue;

    Basemap_def def;
    def.id              = json_string_(item, "id");
    def.name            = json_string_(item, "name");
    def.url_template    = json_string_(item, "url_template");
    def.attribution     = json_string_(item, "attribution");
    def.attribution_url = json_string_(item, "attribution_url");
    if (const Json_value* v = item.find("max_z"); v && v->type == Json_value::Type::Number)
      def.max_z = static_cast<int>(v->num);

    // Skip malformed entries rather than failing the whole catalog.
    if (def.id.empty() || def.url_template.empty())
      continue;
    parsed.push_back(std::move(def));
  }

  if (parsed.empty())
  {
    error = "no valid basemap entries in " + path;
    return false;
  }

  out = std::move(parsed);
  return true;
}

std::string expand_tile_url(const std::string& url_template, int z, int x, int y)
{
  std::string result      = url_template;
  auto        replace_all = [&](const std::string& token, const std::string& value)
  {
    std::size_t pos = 0;
    while ((pos = result.find(token, pos)) != std::string::npos)
    {
      result.replace(pos, token.length(), value);
      pos += value.length();
    }
  };
  replace_all("{z}", std::to_string(z));
  replace_all("{x}", std::to_string(x));
  replace_all("{y}", std::to_string(y));
  return result;
}
} // namespace tiles
