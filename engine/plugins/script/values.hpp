// 스크립트의 공개 값: `export const values = {…}`를 돌리지 않고 읽는다(에디터 인스펙터와 AI가 본다).
// 숫자·글·참거짓·null·배열·객체 리터럴만 안다. 셈이나 변수가 있으면 그 칸만 빠진다.
#pragma once

#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>

#include "prism/city/json.hpp"

namespace prism::script {

class ValuesReader {
public:
  explicit ValuesReader(std::string_view t) : t_(t) {}
  city::Json read() {
    const size_t at = t_.find("export const values");
    if (at == std::string_view::npos) return city::Json::object();
    i_ = t_.find('=', at);
    if (i_ == std::string_view::npos) return city::Json::object();
    ++i_;
    city::Json v;
    skip();
    if (peek() != '{' || !value(&v, 0) || !v.is_obj()) return city::Json::object();
    return v;
  }

private:
  char peek() const { return i_ < t_.size() ? t_[i_] : '\0'; }
  void skip() {
    for (;;) {
      while (std::isspace(static_cast<unsigned char>(peek()))) ++i_;
      if (t_.substr(i_, 2) == "//") i_ = std::min(t_.find('\n', i_), t_.size());
      else if (t_.substr(i_, 2) == "/*") {
        const size_t e = t_.find("*/", i_ + 2);
        i_ = e == std::string_view::npos ? t_.size() : e + 2;
      } else return;
    }
  }
  static bool word(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$'; }
  bool str(std::string* out) {
    const char q = peek();
    for (++i_; i_ < t_.size() && t_[i_] != q; ++i_) {
      if (t_[i_] == '\\' && i_ + 1 < t_.size()) {
        const char c = t_[++i_];
        out->push_back(c == 'n' ? '\n' : c == 't' ? '\t' : c);
      } else {
        if (q == '`' && t_[i_] == '$') return false;
        out->push_back(t_[i_]);
      }
    }
    if (peek() != q) return false;
    ++i_;
    return true;
  }
  // 다음 , 나 닫는 괄호까지 건너뛴다 (못 읽는 셈)
  void past() {
    for (int depth = 0; i_ < t_.size(); ++i_) {
      const char c = t_[i_];
      if (c == '\'' || c == '"' || c == '`') {
        std::string s;
        str(&s);
        --i_;
      } else if (c == '(' || c == '[' || c == '{') ++depth;
      else if (c == ')' || c == ']' || c == '}') {
        if (depth-- == 0) return;
      } else if (c == ',' && depth == 0) return;
    }
  }
  bool ends() {
    skip();
    return peek() == ',' || peek() == '}' || peek() == ']' || peek() == ';' || peek() == '\0';
  }
  bool value(city::Json* out, int depth) {
    skip();
    const char c = peek();
    if (depth > 8) return false;
    if (c == '{') {
      ++i_;
      *out = city::Json::object();
      for (;;) {
        skip();
        if (peek() == '}') return ++i_, true;
        std::string key;
        if (peek() == '"' || peek() == '\'') {
          if (!str(&key)) return false;
        } else {
          while (word(peek())) key.push_back(t_[i_++]);
        }
        skip();
        if (key.empty() || peek() != ':') return false;
        ++i_;
        city::Json v;
        if (value(&v, depth + 1) && ends()) out->set(key, std::move(v));
        else past();
        skip();
        if (peek() == ',') ++i_;
        else if (peek() != '}') return false;
      }
    }
    if (c == '[') {
      ++i_;
      *out = city::Json::array();
      for (;;) {
        skip();
        if (peek() == ']') return ++i_, true;
        city::Json v;
        if (!value(&v, depth + 1) || !ends()) return false;
        out->push(std::move(v));
        if (peek() == ',') ++i_;
        else if (peek() != ']') return false;
      }
    }
    if (c == '"' || c == '\'' || c == '`') {
      std::string s;
      if (!str(&s)) return false;
      *out = city::Json(std::move(s));
      return true;
    }
    size_t e = i_;
    while (e < t_.size() && (word(t_[e]) || t_[e] == '.' || t_[e] == '-' || t_[e] == '+')) ++e;
    const std::string w(t_.substr(i_, e - i_));
    if (w == "true" || w == "false") *out = city::Json(w == "true");
    else if (w == "null") *out = city::Json();
    else {
      char* stop = nullptr;
      const double d = std::strtod(w.c_str(), &stop);
      if (w.empty() || *stop || !(d - d == 0)) return false;
      *out = city::Json(d);
    }
    i_ = e;
    return true;
  }

  std::string_view t_;
  size_t i_ = 0;
};

inline city::Json public_values(std::string_view text) { return ValuesReader(text).read(); }

}  // namespace prism::script
