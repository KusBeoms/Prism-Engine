#pragma once
// JS 규칙과 똑같이 동작하는 작은 도우미: Math.imul·round·max·min·hypot·sign, Number→String, toFixed.
// 도시 생성은 TS 판과 같은 비트를 내야 하므로 std::max·std::round 대신 이것을 쓴다(-0·NaN·반올림 규칙이 다르다).
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <string>

namespace prism::city::js {
inline constexpr double kInf = std::numeric_limits<double>::infinity();
inline constexpr double kPi = 3.141592653589793;

inline std::int32_t imul(std::int64_t a, std::int64_t b) {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}
inline std::uint32_t u32(std::int64_t a) { return static_cast<std::uint32_t>(a); }
/** Math.round: 가장 가까운 정수, .5 는 +∞ 쪽 */
inline double round(double x) {
  if (!std::isfinite(x)) return x;
  double r = std::ceil(x);
  if (r - 0.5 > x) r -= 1.0;
  return r;
}
/** Math.max(a, b): NaN 이 섞이면 NaN, +0 > -0 */
inline double max(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
  if (a > b) return a;
  if (b > a) return b;
  return std::signbit(a) ? b : a;
}
inline double min(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
  if (a < b) return a;
  if (b < a) return b;
  return std::signbit(a) ? a : b;
}
inline double max(std::initializer_list<double> v) { double m = -kInf; for (double x : v) m = max(m, x); return m; }
inline double min(std::initializer_list<double> v) { double m = kInf; for (double x : v) m = min(m, x); return m; }
inline double sign(double x) { return x > 0 ? 1.0 : x < 0 ? -1.0 : x; }
/** `x || d` (0·NaN 이면 d) */
inline double orv(double x, double d) { return (x == 0 || std::isnan(x)) ? d : x; }

/** Math.hypot (V8: 최대값으로 나눈 뒤 Kahan 합) */
inline double hypot(std::initializer_list<double> vals) {
  double mx = 0;
  bool nan = false;
  for (double v : vals) {
    const double a = std::fabs(v);
    if (std::isinf(a)) return kInf;
    if (std::isnan(a)) nan = true;
    else if (a > mx) mx = a;
  }
  if (nan) return std::numeric_limits<double>::quiet_NaN();
  if (mx == 0) return 0;
  double sum = 0, comp = 0;
  for (double v : vals) {
    const double n = std::fabs(v) / mx, s = n * n - comp, p = sum + s;
    comp = (p - sum) - s;
    sum = p;
  }
  return std::sqrt(sum) * mx;
}
inline double hypot(double a, double b) { return hypot({a, b}); }

/** Number.prototype.toString() (기수 10) */
inline std::string num(double v) {
  if (std::isnan(v)) return "NaN";
  if (std::isinf(v)) return v > 0 ? "Infinity" : "-Infinity";
  if (v == 0) return "0";
  char buf[64];
  const auto res = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::scientific);
  std::string s(buf, res.ptr);
  bool neg = false;
  if (s[0] == '-') { neg = true; s.erase(0, 1); }
  const auto epos = s.find('e');
  std::string digits;
  for (std::size_t i = 0; i < epos; ++i) if (s[i] != '.') digits.push_back(s[i]);
  const int e10 = std::atoi(s.c_str() + epos + 1);
  const int k = static_cast<int>(digits.size()), n = e10 + 1;
  std::string out = neg ? "-" : "";
  if (k <= n && n <= 21) {
    out += digits;
    out.append(static_cast<std::size_t>(n - k), '0');
  } else if (0 < n && n <= 21) {
    out += digits.substr(0, static_cast<std::size_t>(n));
    out += '.';
    out += digits.substr(static_cast<std::size_t>(n));
  } else if (-6 < n && n <= 0) {
    out += "0.";
    out.append(static_cast<std::size_t>(-n), '0');
    out += digits;
  } else {
    out += digits[0];
    if (k > 1) { out += '.'; out += digits.substr(1); }
    out += 'e';
    out += (n - 1 >= 0 ? '+' : '-');
    out += std::to_string(std::abs(n - 1));
  }
  return out;
}

/** Number.prototype.toFixed(f): 정확한 십진 값 기준, 딱 가운데면 큰 쪽 */
inline std::string to_fixed(double v, int f) {
  if (!std::isfinite(v) || std::fabs(v) >= 1e21) return num(v);
  char buf[512];
  const double a = std::fabs(v);
  auto r1 = std::to_chars(buf, buf + sizeof buf, a, std::chars_format::fixed, f + 1);
  std::string s1(buf, r1.ptr);
  auto r2 = std::to_chars(buf, buf + sizeof buf, a, std::chars_format::fixed, f + 60);
  std::string s2(buf, r2.ptr);
  std::string out;
  const bool tie = s1.back() == '5' && s2.compare(0, s1.size(), s1) == 0 &&
                   s2.find_first_not_of('0', s1.size()) == std::string::npos;
  if (tie) {
    out = s1.substr(0, s1.size() - 1);
    if (!out.empty() && out.back() == '.') out.pop_back();
    int i = static_cast<int>(out.size()) - 1;
    for (; i >= 0; --i) {
      if (out[static_cast<std::size_t>(i)] == '.') continue;
      if (out[static_cast<std::size_t>(i)] == '9') { out[static_cast<std::size_t>(i)] = '0'; continue; }
      ++out[static_cast<std::size_t>(i)];
      break;
    }
    if (i < 0) out.insert(out.begin(), '1');
  } else {
    auto r = std::to_chars(buf, buf + sizeof buf, a, std::chars_format::fixed, f);
    out.assign(buf, r.ptr);
  }
  if (v < 0) out.insert(out.begin(), '-');
  return out;
}
}  // namespace prism::city::js
