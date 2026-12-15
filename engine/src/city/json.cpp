#include "prism/city/json.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

#include "prism/city/js.hpp"

namespace prism::city {
namespace {
const Json kNull;

struct Parser {
  std::string_view s;
  std::size_t i = 0;
  [[noreturn]] void fail(const char* what) const {
    throw std::runtime_error(std::string("JSON 해석 실패: ") + what + " (위치 " + std::to_string(i) + ")");
  }
  void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i; }
  static void put_utf8(std::string& o, std::uint32_t cp) {
    if (cp < 0x80) o.push_back(static_cast<char>(cp));
    else if (cp < 0x800) { o.push_back(static_cast<char>(0xC0 | (cp >> 6))); o.push_back(static_cast<char>(0x80 | (cp & 0x3f))); }
    else if (cp < 0x10000) {
      o.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      o.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
      o.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
      o.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      o.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
      o.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
      o.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    }
  }
  std::uint32_t hex4() {
    if (i + 4 > s.size()) fail("\\u");
    std::uint32_t v = 0;
    for (int k = 0; k < 4; ++k) {
      const char c = s[i++];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= static_cast<std::uint32_t>(c - '0');
      else if (c >= 'a' && c <= 'f') v |= static_cast<std::uint32_t>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') v |= static_cast<std::uint32_t>(c - 'A' + 10);
      else fail("\\u 숫자");
    }
    return v;
  }
  std::string str() {
    if (s[i] != '"') fail("문자열");
    ++i;
    std::string o;
    while (true) {
      if (i >= s.size()) fail("문자열 끝");
      const char c = s[i++];
      if (c == '"') break;
      if (c != '\\') { o.push_back(c); continue; }
      if (i >= s.size()) fail("이스케이프");
      const char e = s[i++];
      switch (e) {
        case '"': o.push_back('"'); break;
        case '\\': o.push_back('\\'); break;
        case '/': o.push_back('/'); break;
        case 'b': o.push_back('\b'); break;
        case 'f': o.push_back('\f'); break;
        case 'n': o.push_back('\n'); break;
        case 'r': o.push_back('\r'); break;
        case 't': o.push_back('\t'); break;
        case 'u': {
          std::uint32_t cp = hex4();
          if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
            i += 2;
            const std::uint32_t lo = hex4();
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          }
          put_utf8(o, cp);
          break;
        }
        default: fail("이스케이프 문자");
      }
    }
    return o;
  }
  Json value() {
    ws();
    if (i >= s.size()) fail("값");
    const char c = s[i];
    if (c == '{') {
      ++i;
      Json::Object o;
      ws();
      if (i < s.size() && s[i] == '}') { ++i; return Json(std::move(o)); }
      while (true) {
        ws();
        std::string k = str();
        ws();
        if (i >= s.size() || s[i] != ':') fail(":");
        ++i;
        Json v = value();
        bool dup = false;
        for (auto& kv : o) if (kv.first == k) { kv.second = std::move(v); dup = true; break; }
        if (!dup) o.emplace_back(std::move(k), std::move(v));
        ws();
        if (i < s.size() && s[i] == ',') { ++i; continue; }
        if (i < s.size() && s[i] == '}') { ++i; break; }
        fail("객체");
      }
      return Json(std::move(o));
    }
    if (c == '[') {
      ++i;
      Json::Array a;
      ws();
      if (i < s.size() && s[i] == ']') { ++i; return Json(std::move(a)); }
      while (true) {
        a.push_back(value());
        ws();
        if (i < s.size() && s[i] == ',') { ++i; continue; }
        if (i < s.size() && s[i] == ']') { ++i; break; }
        fail("배열");
      }
      return Json(std::move(a));
    }
    if (c == '"') return Json(str());
    if (s.substr(i, 4) == "true") { i += 4; return Json(true); }
    if (s.substr(i, 5) == "false") { i += 5; return Json(false); }
    if (s.substr(i, 4) == "null") { i += 4; return Json(nullptr); }
    double d = 0;
    const char* b = s.data() + i;
    const char* p = b;
    if (*p == '-') ++p;
#if defined(__cpp_lib_to_chars)
    const auto r = std::from_chars(p, s.data() + s.size(), d);
    if (r.ec != std::errc{}) fail("숫자");
    const char* end = r.ptr;
#else
    // Apple libc++ 등 실수 from_chars가 없는 표준 라이브러리: strtod("C" 로캘, 올바르게 반올림)로 읽는다.
    std::size_t n = 0;
    while (p + n < s.data() + s.size() && std::strchr("0123456789.eE+-", p[n])) ++n;
    const std::string digits(p, n);
    char* stop = nullptr;
    d = std::strtod(digits.c_str(), &stop);
    if (stop == digits.c_str()) fail("숫자");
    const char* end = p + (stop - digits.c_str());
#endif
    if (*b == '-') d = -d;
    i = static_cast<std::size_t>(end - s.data());
    return Json(d);
  }
};
}  // namespace

const Json& Json::operator[](std::string_view key) const {
  if (!is_obj()) return kNull;
  for (const auto& kv : obj()) if (kv.first == key) return kv.second;
  return kNull;
}
bool Json::has(std::string_view key) const {
  if (!is_obj()) return false;
  for (const auto& kv : obj()) if (kv.first == key) return true;
  return false;
}
Json& Json::set(std::string_view key, Json v) {
  for (auto& kv : obj()) if (kv.first == key) { kv.second = std::move(v); return kv.second; }
  obj().emplace_back(std::string(key), std::move(v));
  return obj().back().second;
}
void Json::erase(std::string_view key) {
  auto& o = obj();
  o.erase(std::remove_if(o.begin(), o.end(), [&](const auto& kv) { return kv.first == key; }), o.end());
}

Json Json::parse(std::string_view text) {
  Parser p{text};
  Json v = p.value();
  p.ws();
  if (p.i != text.size()) p.fail("남은 글자");
  return v;
}

namespace {
// 문법 검사기: 해석기와 같은 문법을 예외 없이 걷는다. 깊이는 256까지.
struct Checker {
  std::string_view s;
  std::size_t i = 0;
  void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i; }
  bool lit(std::string_view w) {
    if (s.substr(i, w.size()) != w) return false;
    i += w.size();
    return true;
  }
  static bool digit(char c) { return c >= '0' && c <= '9'; }
  bool number() {
    if (i < s.size() && s[i] == '-') ++i;
    if (i >= s.size() || !digit(s[i])) return false;
    if (s[i] == '0') ++i;
    else while (i < s.size() && digit(s[i])) ++i;
    if (i < s.size() && s[i] == '.') {
      ++i;
      if (i >= s.size() || !digit(s[i])) return false;
      while (i < s.size() && digit(s[i])) ++i;
    }
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
      ++i;
      if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
      if (i >= s.size() || !digit(s[i])) return false;
      while (i < s.size() && digit(s[i])) ++i;
    }
    return true;
  }
  bool string() {
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    while (i < s.size()) {
      const char c = s[i++];
      if (c == '"') return true;
      if (static_cast<unsigned char>(c) < 0x20) return false;
      if (c != '\\') continue;
      if (i >= s.size()) return false;
      const char e = s[i++];
      if (e == 'u') {
        for (int k = 0; k < 4; ++k, ++i)
          if (i >= s.size() || !std::isxdigit(static_cast<unsigned char>(s[i]))) return false;
      } else if (!std::strchr("\"\\/bfnrt", e)) {
        return false;
      }
    }
    return false;
  }
  bool value(int depth) {
    if (depth > 256) return false;
    ws();
    if (i >= s.size()) return false;
    const char c = s[i];
    if (c == '{') {
      ++i;
      ws();
      if (i < s.size() && s[i] == '}') { ++i; return true; }
      while (true) {
        ws();
        if (!string()) return false;
        ws();
        if (i >= s.size() || s[i++] != ':') return false;
        if (!value(depth + 1)) return false;
        ws();
        if (i >= s.size()) return false;
        if (s[i] == ',') { ++i; continue; }
        if (s[i] == '}') { ++i; return true; }
        return false;
      }
    }
    if (c == '[') {
      ++i;
      ws();
      if (i < s.size() && s[i] == ']') { ++i; return true; }
      while (true) {
        if (!value(depth + 1)) return false;
        ws();
        if (i >= s.size()) return false;
        if (s[i] == ',') { ++i; continue; }
        if (s[i] == ']') { ++i; return true; }
        return false;
      }
    }
    if (c == '"') return string();
    if (c == 't') return lit("true");
    if (c == 'f') return lit("false");
    if (c == 'n') return lit("null");
    return number();
  }
};
}  // namespace

bool Json::valid(std::string_view text) {
  Checker c{text};
  if (!c.value(0)) return false;
  c.ws();
  return c.i == text.size();
}

std::string json_quote(std::string_view s) {
  std::string o;
  o.reserve(s.size() + 2);
  o.push_back('"');
  static const char* hex = "0123456789abcdef";
  for (const char ch : s) {
    const auto c = static_cast<unsigned char>(ch);
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\b': o += "\\b"; break;
      case '\f': o += "\\f"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      default:
        if (c < 0x20) { o += "\\u00"; o.push_back(hex[c >> 4]); o.push_back(hex[c & 15]); }
        else o.push_back(ch);
    }
  }
  o.push_back('"');
  return o;
}

std::size_t utf16_length(std::string_view s) {
  std::size_t n = 0;
  for_utf16(s, [&](std::uint32_t) { ++n; });
  return n;
}

void Json::write(std::string& out, bool sorted) const {
  switch (type()) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += as_bool() ? "true" : "false"; break;
    case Type::Number: {
      const double d = as_num();
      out += std::isfinite(d) ? js::num(d) : "null";
      break;
    }
    case Type::String: out += json_quote(as_str()); break;
    case Type::Array: {
      out.push_back('[');
      bool first = true;
      for (const auto& v : arr()) {
        if (!first) out.push_back(',');
        first = false;
        v.write(out, sorted);
      }
      out.push_back(']');
      break;
    }
    case Type::Object: {
      out.push_back('{');
      std::vector<const std::pair<std::string, Json>*> kv;
      kv.reserve(obj().size());
      for (const auto& p : obj()) kv.push_back(&p);
      if (sorted) {
        // JS 의 문자열 정렬은 UTF-16 코드 단위 순: ASCII·한글(BMP)은 UTF-8 바이트 순과 같다
        std::stable_sort(kv.begin(), kv.end(), [](auto* a, auto* b) { return a->first < b->first; });
      }
      bool first = true;
      for (const auto* p : kv) {
        if (!first) out.push_back(',');
        first = false;
        out += json_quote(p->first);
        out.push_back(':');
        p->second.write(out, sorted);
      }
      out.push_back('}');
      break;
    }
  }
}
std::string Json::stringify() const { std::string o; write(o, false); return o; }
std::string Json::canonical() const { std::string o; write(o, true); return o; }
}  // namespace prism::city
