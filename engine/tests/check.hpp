// 의존성 없는 작은 테스트 도구. 네이티브와 Emscripten(node)에서 똑같이 돈다.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <string>
#include <vector>

namespace prism::test {

struct Case {
  const char* name;
  std::function<void()> fn;
};

inline std::vector<Case>& cases() {
  static std::vector<Case> c;
  return c;
}
inline int& failures() {
  static int f = 0;
  return f;
}

struct Register {
  Register(const char* name, std::function<void()> fn) { cases().push_back({name, std::move(fn)}); }
};

inline void fail(const char* file, int line, const std::string& what) {
  ++failures();
  std::fprintf(stderr, "  FAIL %s:%d: %s\n", file, line, what.c_str());
}

inline int run_all() {
  int failed_cases = 0;
  // 출력을 바로 내보낸다: 테스트가 죽어도 어디까지 왔는지 로그에 남는다(CI는 파이프라 버퍼가 쌓인다).
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const char* only = std::getenv("PRISM_TEST");  // 이름에 이 글이 든 것만 (빠른 되풀이용)
  for (auto& c : cases()) {
    if (only && *only && !std::strstr(c.name, only)) continue;
    int before = failures();
    std::fprintf(stderr, "---- %s\n", c.name);
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
      c.fn();
    } catch (const std::exception& e) {
      ++failures();
      std::fprintf(stderr, "  FAIL 잡지 못한 예외: %s\n", e.what());
    } catch (...) {
      ++failures();
      std::fprintf(stderr, "  FAIL 잡지 못한 예외\n");
    }
#else
    c.fn();
#endif
    bool ok = failures() == before;
    if (!ok) ++failed_cases;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", c.name);
  }
  std::printf("%zu cases, %d failed\n", cases().size(), failed_cases);
  return failed_cases == 0 ? 0 : 1;
}

}  // namespace prism::test

#define PRISM_TEST_CAT_(a, b) a##b
#define PRISM_TEST_CAT(a, b) PRISM_TEST_CAT_(a, b)
#define TEST_CASE(name)                                                                          \
  static void PRISM_TEST_CAT(prism_test_fn_, __LINE__)();                                         \
  static ::prism::test::Register PRISM_TEST_CAT(prism_test_reg_, __LINE__)(name, PRISM_TEST_CAT(prism_test_fn_, __LINE__)); \
  static void PRISM_TEST_CAT(prism_test_fn_, __LINE__)()

#define CHECK(cond) \
  do { if (!(cond)) ::prism::test::fail(__FILE__, __LINE__, #cond); } while (0)
#define CHECK_EQ(a, b)                                                                   \
  do {                                                                                   \
    auto&& prism_a_ = (a);                                                               \
    auto&& prism_b_ = (b);                                                               \
    if (!(prism_a_ == prism_b_))                                                         \
      ::prism::test::fail(__FILE__, __LINE__, std::string(#a " == " #b " (got ") +      \
                                                  ::prism::test::show(prism_a_) + " vs " + \
                                                  ::prism::test::show(prism_b_) + ")"); \
  } while (0)

namespace prism::test {
inline std::string show(const std::string& s) { return "\"" + s + "\""; }
inline std::string show(const char* s) { return s ? "\"" + std::string(s) + "\"" : "null"; }
inline std::string show(bool b) { return b ? "true" : "false"; }
template <class T>
std::string show(const T& v) {
  if constexpr (requires { std::to_string(v); }) return std::to_string(v);
  else if constexpr (requires { std::string(v); }) return "\"" + std::string(v) + "\"";
  else return "?";
}
}  // namespace prism::test
