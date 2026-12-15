#pragma once
// 작은 JSON 값. 도시 원본(city.source.json)을 읽고, 결과(city.compiled.json)를 JS 와 같은 글자로 쓴다.
// 객체는 넣은 순서를 지킨다(JSON.stringify 와 같은 출력). canonical() 은 키를 정렬한 정규형(bytes.ts canonicalJson).
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace prism::city {

class Json {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };
  using Array = std::vector<Json>;
  using Object = std::vector<std::pair<std::string, Json>>;

  Json() = default;
  Json(std::nullptr_t) {}
  Json(bool b) : v_(b) {}
  Json(double d) : v_(d) {}
  Json(int d) : v_(static_cast<double>(d)) {}
  Json(long d) : v_(static_cast<double>(d)) {}
  Json(long long d) : v_(static_cast<double>(d)) {}
  Json(unsigned d) : v_(static_cast<double>(d)) {}
  Json(unsigned long d) : v_(static_cast<double>(d)) {}
  Json(unsigned long long d) : v_(static_cast<double>(d)) {}
  Json(const char* s) : v_(std::string(s)) {}
  Json(std::string s) : v_(std::move(s)) {}
  Json(std::string_view s) : v_(std::string(s)) {}
  Json(Array a) : v_(std::move(a)) {}
  Json(Object o) : v_(std::move(o)) {}

  static Json array() { return Json(Array{}); }
  static Json object() { return Json(Object{}); }
  /** 숫자 목록 → 배열 */
  template <class It>
  static Json numbers(It b, It e) {
    Array a;
    for (; b != e; ++b) a.emplace_back(static_cast<double>(*b));
    return Json(std::move(a));
  }

  Type type() const { return static_cast<Type>(v_.index()); }
  bool is_null() const { return type() == Type::Null; }
  bool is_bool() const { return type() == Type::Bool; }
  bool is_num() const { return type() == Type::Number; }
  bool is_str() const { return type() == Type::String; }
  bool is_arr() const { return type() == Type::Array; }
  bool is_obj() const { return type() == Type::Object; }

  bool as_bool() const { return std::get<bool>(v_); }
  double as_num() const { return std::get<double>(v_); }
  const std::string& as_str() const { return std::get<std::string>(v_); }
  const Array& arr() const { return std::get<Array>(v_); }
  Array& arr() { return std::get<Array>(v_); }
  const Object& obj() const { return std::get<Object>(v_); }
  Object& obj() { return std::get<Object>(v_); }

  /** 객체의 키 값(없으면 null 값을 가리킨다). 객체가 아니면 null */
  const Json& operator[](std::string_view key) const;
  const Json& operator[](std::size_t i) const { return arr()[i]; }
  bool has(std::string_view key) const;
  /** 키 설정: 있으면 덮어쓰고 없으면 끝에 붙인다 */
  Json& set(std::string_view key, Json v);
  void erase(std::string_view key);
  Json& push(Json v) { arr().push_back(std::move(v)); return arr().back(); }
  std::size_t size() const { return is_arr() ? arr().size() : is_obj() ? obj().size() : 0; }

  // 편의 읽기: 없거나 형이 다르면 기본값
  double num(std::string_view key, double d) const { const Json& j = (*this)[key]; return j.is_num() ? j.as_num() : d; }
  std::string str(std::string_view key, std::string d = {}) const { const Json& j = (*this)[key]; return j.is_str() ? j.as_str() : d; }
  bool flag(std::string_view key, bool d) const { const Json& j = (*this)[key]; return j.is_bool() ? j.as_bool() : d; }

  static Json parse(std::string_view text);
  /** 예외 없이 문법만 본다(JSON 표준 그대로). 웹 빌드는 예외를 잡지 못하므로 parse 전에 부른다. */
  static bool valid(std::string_view text);
  /** JSON.stringify(v) 와 같은 글자 */
  std::string stringify() const;
  /** 키 정렬 정규형 (bytes.ts canonicalJson) */
  std::string canonical() const;

  friend bool operator==(const Json& a, const Json& b) { return a.v_ == b.v_; }

 private:
  void write(std::string& out, bool sorted) const;
  std::variant<std::nullptr_t, bool, double, std::string, Array, Object> v_{nullptr};
};

/** JSON.stringify(문자열) */
std::string json_quote(std::string_view s);
/** UTF-8 → UTF-16 코드 단위 수 (JS 의 string.length) */
std::size_t utf16_length(std::string_view s);
/** UTF-8 문자열의 UTF-16 코드 단위를 차례로 넘긴다 */
template <class F>
void for_utf16(std::string_view s, F&& f) {
  for (std::size_t i = 0; i < s.size();) {
    const auto c = static_cast<unsigned char>(s[i]);
    std::uint32_t cp;
    std::size_t n;
    if (c < 0x80) { cp = c; n = 1; }
    else if ((c >> 5) == 6) { cp = c & 0x1fu; n = 2; }
    else if ((c >> 4) == 14) { cp = c & 0x0fu; n = 3; }
    else { cp = c & 0x07u; n = 4; }
    for (std::size_t k = 1; k < n && i + k < s.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3fu);
    i += n;
    if (cp >= 0x10000) {
      cp -= 0x10000;
      f(static_cast<std::uint32_t>(0xD800 + (cp >> 10)));
      f(static_cast<std::uint32_t>(0xDC00 + (cp & 0x3ff)));
    } else {
      f(cp);
    }
  }
}
}  // namespace prism::city
