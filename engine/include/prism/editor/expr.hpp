// 숫자 칸 식: 인스펙터와 G/R/S 숫자 입력이 쓴다.
//   "12.5", "2*(3+4)", "x*2"(x는 지금 값)  → 그 값(절대)
//   "=5"                                   → 5 (절대)
//   "+5", "*2", "/4", "+=5", "-=5", "*=2"  → 지금 값에 더하기·곱하기·나누기(상대)
//   "-5"                                   → -5 (빼기는 "-="로)
#pragma once

#include <cctype>
#include <cmath>
#include <optional>
#include <string_view>

namespace prism::editor {

namespace expr_detail {
struct Parser {
  std::string_view s;
  size_t i = 0;
  double x = 0;
  bool ok = true;
  void ws() {
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
  }
  bool eat(char c) {
    ws();
    if (i < s.size() && s[i] == c) {
      ++i;
      return true;
    }
    return false;
  }
  double factor(int depth) {
    if (depth > 64) {
      ok = false;
      return 0;
    }
    ws();
    if (eat('-')) return -factor(depth + 1);
    if (eat('+')) return factor(depth + 1);
    if (eat('(')) {
      double v = sum(depth + 1);
      if (!eat(')')) ok = false;
      return v;
    }
    ws();
    if (i < s.size() && (s[i] == 'x' || s[i] == 'X')) {
      ++i;
      return x;
    }
    if (i + 1 < s.size() && s.substr(i, 2) == "pi") {
      i += 2;
      return 3.14159265358979323846;
    }
    size_t start = i;
    while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.' || s[i] == ',')) ++i;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E') && i > start) {
      size_t j = i + 1;
      if (j < s.size() && (s[j] == '+' || s[j] == '-')) ++j;
      if (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) {
        i = j;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
      }
    }
    if (i == start) {
      ok = false;
      return 0;
    }
    // 소수점 쉼표(1,5)도 받는다
    double v = 0, frac = 0, scale = 1;
    bool dot = false;
    size_t k = start;
    for (; k < i && s[k] != 'e' && s[k] != 'E'; ++k) {
      if (s[k] == '.' || s[k] == ',') {
        if (dot) ok = false;
        dot = true;
        continue;
      }
      if (dot) {
        scale *= 0.1;
        frac += (s[k] - '0') * scale;
      } else {
        v = v * 10 + (s[k] - '0');
      }
    }
    v += frac;
    if (k < i) {  // 지수
      ++k;
      int sign = 1;
      if (s[k] == '+' || s[k] == '-') sign = s[k++] == '-' ? -1 : 1;
      int e = 0;
      for (; k < i; ++k) e = e * 10 + (s[k] - '0');
      v *= std::pow(10.0, sign * e);
    }
    return v;
  }
  double product(int depth) {
    double v = factor(depth);
    for (;;) {
      if (eat('*')) v *= factor(depth);
      else if (eat('/')) {
        const double d = factor(depth);
        if (d == 0) ok = false;
        else v /= d;
      } else return v;
    }
  }
  double sum(int depth) {
    double v = product(depth);
    for (;;) {
      if (eat('+')) v += product(depth);
      else if (eat('-')) v -= product(depth);
      else return v;
    }
  }
};
}  // namespace expr_detail

inline std::optional<double> eval_number_expr(std::string_view text, double current) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
  if (text.empty()) return std::nullopt;
  char op = 0;
  if (text.size() >= 2 && text[1] == '=' && (text[0] == '+' || text[0] == '-' || text[0] == '*' || text[0] == '/')) {
    op = text[0];
    text.remove_prefix(2);
  } else if (text[0] == '+' || text[0] == '*' || text[0] == '/') {
    op = text[0];
    text.remove_prefix(1);
  } else if (text[0] == '=') {
    text.remove_prefix(1);
  }
  expr_detail::Parser p{text, 0, current};
  double v = p.sum(0);
  p.ws();
  if (!p.ok || p.i != text.size() || !std::isfinite(v)) return std::nullopt;
  switch (op) {
    case '+': v = current + v; break;
    case '-': v = current - v; break;
    case '*': v = current * v; break;
    case '/':
      if (v == 0) return std::nullopt;
      v = current / v;
      break;
    default: break;
  }
  return std::isfinite(v) ? std::optional<double>(v) : std::nullopt;
}

}  // namespace prism::editor
