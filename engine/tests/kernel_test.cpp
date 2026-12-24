#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Commands;
using prism::Kernel;

namespace {


int g_calls = 0;
int32_t counter(void*, const char*, PrismCommandCtx*) {
  ++g_calls;
  return 0;
}
int32_t broken(void*, const char*, PrismCommandCtx*) { return 3; }

void on_msg(void* user, const void* msg, uint32_t size) {
  auto* sum = static_cast<int*>(user);
  if (size == sizeof(int)) *sum += *static_cast<const int*>(msg);
  else *sum += 1000;
}

Kernel* g_k = nullptr;
void republish(void* user, const void*, uint32_t) {
  auto* topic = static_cast<uint32_t*>(user);
  int v = 1;
  g_k->bus().publish(*topic, &v, sizeof v);
}

}  // namespace

TEST_CASE("명령 이름 규칙: scope.verb, 밑줄 금지") {
  CHECK(Commands::valid_name("scene.list"));
  CHECK(Commands::valid_name("gfx.setPost"));
  CHECK(Commands::valid_name("a.b.c"));
  CHECK(!Commands::valid_name("scene_list"));
  CHECK(!Commands::valid_name("scene"));
  CHECK(!Commands::valid_name(".scene"));
  CHECK(!Commands::valid_name("scene."));
  CHECK(!Commands::valid_name("a..b"));
  CHECK(!Commands::valid_name("a.b c"));
  CHECK_EQ(Commands::tool_name("scene.list"), std::string("scene_list"));
}

TEST_CASE("명령: 등록, 중복 거절, 호출, 실패 코드") {
  Commands c;
  CHECK_EQ(c.add({"test.count", "센다", nullptr, counter, nullptr}, "t"), 0);
  CHECK_EQ(c.add({"test.count", "또", nullptr, counter, nullptr}, "t"), -2);
  CHECK_EQ(c.add({"test_bad", "", nullptr, counter, nullptr}, "t"), -1);
  CHECK_EQ(c.add({"test.nofn", "", nullptr, nullptr, nullptr}, "t"), -3);
  CHECK_EQ(c.add({"test.broken", "", nullptr, broken, nullptr}, "t"), 0);
  g_calls = 0;
  auto r = c.call("test.count", "{}");
  CHECK(r.ok);
  CHECK_EQ(r.json, std::string("null"));
  CHECK_EQ(g_calls, 1);
  auto bad = c.call("test.broken", "{}");
  CHECK(!bad.ok);
  CHECK_EQ(bad.error, std::string("command failed with code 3"));
  auto missing = c.call("nope.nope", "{}");
  CHECK(!missing.ok);
  // 스키마를 안 주면 빈 객체 스키마가 들어간다
  auto lst = c.list();
  CHECK_EQ(lst.front().schema_json, std::string("{\"type\":\"object\"}"));
  c.remove_plugin("t");
  CHECK(c.list().empty());
}

namespace {
Commands* g_c = nullptr;
std::vector<std::pair<std::string, double>> g_marks;
int32_t nested(void*, const char*, PrismCommandCtx*) { return g_c->call("t.slow", "{}").ok ? 0 : 1; }
int32_t slow_one(void*, const char*, PrismCommandCtx*) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(12);
  while (std::chrono::steady_clock::now() < end) {}
  return 0;
}
}  // namespace

TEST_CASE("느린 명령: 바깥 명령만 이름과 시간으로 남기고, 읽기 명령은 느렸던 뒤부터 시작을 알린다") {
  Commands c;
  g_c = &c;
  g_marks.clear();
  CHECK_EQ(c.slow_ms(), 500.0);
  const char* read = "{\"type\":\"object\",\"x-readonly\":true}";
  c.add({"t.fast", "", nullptr, counter, nullptr}, "t");
  c.add({"t.read", "", read, counter, nullptr}, "t");
  c.add({"t.slow", "", read, slow_one, nullptr}, "t");
  c.add({"t.nested", "", nullptr, nested, nullptr}, "t");
  c.call("t.slow", "{}");
  CHECK(c.slow().empty());  // 12 ms는 느린 것이 아니다
  c.set_slow_ms(10);
  c.set_watch([](const char* name, double ms) { g_marks.emplace_back(name, ms); });
  c.call("t.read", "{}");
  c.call("t.none", "{}");
  CHECK(g_marks.empty());  // 읽기 명령과 없는 명령은 알리지 않는다
  c.call("t.fast", "{}");
  CHECK(g_marks.size() == 2);
  if (!(g_marks.size() == 2)) return;
  CHECK(g_marks[0].first == "t.fast" && g_marks[0].second < 0 && g_marks[1].second >= 0);
  CHECK(c.slow().empty());
  g_marks.clear();
  c.call("t.nested", "{\"secret\":\"값\"}");
  CHECK(c.slow().size() == 1);
  if (!(c.slow().size() == 1)) return;
  CHECK_EQ(c.slow()[0].name, std::string("t.nested"));
  CHECK(c.slow()[0].ms >= 10);
  CHECK_EQ(g_marks.size(), size_t(2));
  g_marks.clear();
  c.call("t.slow", "{}");  // 처음 느린 읽기: 끝만
  CHECK_EQ(g_marks.size(), size_t(1));
  c.call("t.slow", "{}");  // 다음부터 시작도
  CHECK_EQ(g_marks.size(), size_t(3));
  c.set_slow_ms(0);
  for (size_t i = 0; i < Commands::kSlowKept + 5; ++i) c.call("t.fast", "{}");
  CHECK_EQ(c.slow().size(), Commands::kSlowKept);
}

TEST_CASE("JSON 문자열 이스케이프") {
  CHECK_EQ(prism::json_quote("a\"b\\c\n"), std::string("\"a\\\"b\\\\c\\n\""));
  CHECK_EQ(prism::json_quote(std::string("\x01", 1)), std::string("\"\\u0001\""));
}

TEST_CASE("버스: 같은 이름은 같은 id, 프레임에 모았다가 한 번에 전달") {
  prism::Bus bus;
  uint32_t a = bus.topic("a");
  uint32_t b = bus.topic("b");
  CHECK(a != 0);
  CHECK(a != b);
  CHECK_EQ(bus.topic("a"), a);
  CHECK_EQ(std::string(bus.topic_name(b)), std::string("b"));
  int sum_a = 0, sum_b = 0;
  CHECK_EQ(bus.subscribe(a, on_msg, &sum_a), 0);
  CHECK_EQ(bus.subscribe(b, on_msg, &sum_b), 0);
  CHECK_EQ(bus.subscribe(0, on_msg, &sum_b), -1);
  int v1 = 3, v2 = 4;
  bus.publish(a, &v1, sizeof v1);
  bus.publish(a, &v2, sizeof v2);
  bus.publish(b, nullptr, 0);
  CHECK_EQ(sum_a, 0);  // dispatch 전에는 아무것도 전달하지 않는다
  CHECK_EQ(bus.pending(), 3u);
  CHECK_EQ(bus.dispatch(), 3u);
  CHECK_EQ(sum_a, 7);
  CHECK_EQ(sum_b, 1000);
  CHECK_EQ(bus.dispatch(), 0u);
}

TEST_CASE("버스: 전달 중에 보낸 메시지는 다음 프레임으로 간다") {
  Kernel k;
  g_k = &k;
  uint32_t t = k.bus().topic("loop");
  uint32_t sink = k.bus().topic("sink");
  int got = 0;
  k.bus().subscribe(t, republish, &sink);
  k.bus().subscribe(sink, on_msg, &got);
  int v = 0;
  k.bus().publish(t, &v, sizeof v);
  k.frame();
  CHECK_EQ(got, 0);
  CHECK_EQ(k.bus().pending(), 1u);
  k.frame();
  CHECK_EQ(got, 1);
  g_k = nullptr;
}

TEST_CASE("커널 명령과 C 함수: kernel.commands, prism_command_call") {
  Kernel k;
  CHECK(k.commands().has("kernel.plugins"));
  CHECK(k.commands().has("kernel.commands"));
  char* list = prism_command_list();
  std::string s = list;
  prism_string_free(list);
  CHECK(s.find("\"tool\":\"kernel_plugins\"") != std::string::npos);
  char* r = prism_command_call("kernel.plugins", "{}");
  CHECK_EQ(std::string(r), std::string("{\"ok\":true,\"result\":[]}"));
  prism_string_free(r);
  r = prism_command_call("nope.nope", nullptr);
  CHECK_EQ(std::string(r), std::string("{\"ok\":false,\"error\":\"unknown command: nope.nope\"}"));
  prism_string_free(r);
}

TEST_CASE("로그: 최소 레벨 아래는 버린다") {
  prism::Log log;
  int n = 0;
  log.set_sink([&](const prism::LogRecord&) { ++n; });
  log.write(PRISM_LOG_DEBUG, "x", "숨김");
  log.write(PRISM_LOG_WARN, "x", "보임");
  CHECK_EQ(n, 1);
  log.set_min_level(PRISM_LOG_DEBUG);
  log.write(PRISM_LOG_DEBUG, "x", "보임");
  CHECK_EQ(n, 2);
}

TEST_CASE("플러그인별 시간: 명령은 플러그인 이름으로, 메시지는 구독한 owner로 잰다") {
  Commands c;
  CHECK_EQ(c.add({"test.count", "센다", nullptr, counter, nullptr}, "plug.a"), 0);
  CHECK_EQ(c.add({"test.broken", "", nullptr, broken, nullptr}, "plug.b"), 0);
  c.call("test.count", "{}");
  c.call("test.count", "{}");
  c.call("test.broken", "{}");
  c.call("nope.nope", "{}");  // 없는 명령은 아무 플러그인에도 안 잡힌다
  CHECK_EQ(c.times().size(), size_t(2));
  CHECK_EQ(c.times().at("plug.a").calls, uint64_t(2));
  CHECK_EQ(c.times().at("plug.b").calls, uint64_t(1));
  CHECK(c.times().at("plug.a").ms >= 0);
  c.reset_times();
  CHECK(c.times().empty());

  prism::Bus bus;
  const uint32_t t = bus.topic("t");
  int a = 0, b = 0, owner_a = 0;
  bus.subscribe(t, on_msg, &a, &owner_a);
  bus.subscribe(t, on_msg, &b);
  int v = 1;
  bus.publish(t, &v, sizeof v);
  bus.publish(t, &v, sizeof v);
  bus.dispatch();
  CHECK_EQ(bus.times().at(&owner_a).messages, uint64_t(2));
  CHECK_EQ(bus.times().at(nullptr).messages, uint64_t(2));
  bus.reset_times();
  CHECK(bus.times().empty());
}
