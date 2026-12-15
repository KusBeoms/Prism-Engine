#include <string>
#include <vector>

#include "check.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;

extern "C" const PrismPluginV1* prism_plugin_v1_entry_prism_test_hello(void);
extern "C" const PrismPluginV1* prism_plugin_v1_entry_prism_test_dep(void);

namespace {

std::vector<std::string> plugin_ups(Kernel& k, std::vector<std::string>& out) {
  k.log().set_min_level(PRISM_LOG_DEBUG);
  k.log().set_sink([&](const prism::LogRecord& r) {
    if (r.message.rfind("plugin up: ", 0) == 0) out.push_back(r.message.substr(11));
  });
  return out;
}

PrismPluginV1 g_future;
const PrismPluginV1* future_entry() {
  g_future = *prism_plugin_v1_entry_prism_test_dep();
  g_future.name = "prism.test.future";
  g_future.engine_api = PRISM_ENGINE_API_VERSION + 1;
  return &g_future;
}

PrismPluginV1 g_badabi;
const PrismPluginV1* badabi_entry() {
  g_badabi = *prism_plugin_v1_entry_prism_test_dep();
  g_badabi.name = "prism.test.badabi";
  g_badabi.abi = 99;
  return &g_badabi;
}

int32_t refuse(const PrismHostApiV1*, void**) { return 5; }
PrismPluginV1 g_refuse;
const PrismPluginV1* refuse_entry() {
  g_refuse = *prism_plugin_v1_entry_prism_test_hello();
  g_refuse.name = "prism.test.refuse";
  static const char* const deps[] = {"prism.test.hello"};
  g_refuse.depends = deps;
  g_refuse.depends_count = 1;
  g_refuse.register_plugin = refuse;
  return &g_refuse;
}

PrismPluginV1 g_orphan;
const PrismPluginV1* orphan_entry() {
  g_orphan = *prism_plugin_v1_entry_prism_test_dep();
  g_orphan.name = "prism.test.orphan";
  static const char* const deps[] = {"prism.test.nothere"};
  g_orphan.depends = deps;
  return &g_orphan;
}

}  // namespace

TEST_CASE("정적 등록 표: 의존 순서대로 올리고 거꾸로 내린다") {
  Kernel k;
  std::vector<std::string> ups;
  plugin_ups(k, ups);
  std::string err;
  CHECK(k.plugins().add_builtin(&err));
  CHECK(k.plugins().start(&err));
  CHECK_EQ(err, std::string());
  CHECK_EQ(ups.size(), size_t(2));
  if (ups.size() == 2) {
    CHECK_EQ(ups[0], std::string("prism.test.hello"));
    CHECK_EQ(ups[1], std::string("prism.test.dep"));
  }
  CHECK(k.commands().has("hello.echo"));
  CHECK(k.commands().has("dep.ok"));
  auto st = k.commands().call("kernel.plugins", "{}");
  CHECK(st.ok);
  CHECK(st.json.find("\"name\":\"prism.test.hello\",\"version\":\"1.0.0\",\"source\":\"static\",\"active\":true") !=
        std::string::npos);
  k.plugins().stop();
  CHECK(!k.commands().has("hello.echo"));
  CHECK(!k.commands().has("dep.ok"));
}

TEST_CASE("플러그인 명령과 토픽이 호스트 표를 지나 돈다") {
  Kernel k;
  CHECK(k.plugins().add_static(prism_plugin_v1_entry_prism_test_hello));
  CHECK(k.plugins().start());
  auto echo = k.commands().call("hello.echo", "{\"x\":1}");
  CHECK(echo.ok);
  CHECK_EQ(echo.json, std::string("{\"x\":1}"));
  CHECK(k.commands().call("hello.ping", "{}").ok);
  CHECK_EQ(k.commands().call("hello.received", "{}").json, std::string("{\"count\":0,\"last\":0}"));
  k.frame();
  CHECK_EQ(k.commands().call("hello.received", "{}").json, std::string("{\"count\":1,\"last\":7}"));
  auto f = k.commands().call("hello.fail", "{}");
  CHECK(!f.ok);
  CHECK_EQ(f.error, std::string("hello.fail always fails"));
  // 명령 목록에 플러그인 이름과 MCP 도구 이름이 붙는다
  std::string list = k.commands().list_json();
  CHECK(list.find("\"name\":\"hello.echo\",\"tool\":\"hello_echo\"") != std::string::npos);
  CHECK(list.find("\"plugin\":\"prism.test.hello\"") != std::string::npos);
}

TEST_CASE("로더가 거절하는 경우: 중복, ABI, 엔진 API, 없는 의존") {
  {
    Kernel k;
    std::string err;
    CHECK(k.plugins().add_static(prism_plugin_v1_entry_prism_test_hello, &err));
    CHECK(!k.plugins().add_static(prism_plugin_v1_entry_prism_test_hello, &err));
    CHECK_EQ(err, std::string("duplicate plugin: prism.test.hello"));
    CHECK(!k.plugins().add_static(badabi_entry, &err));
    CHECK(err.find("plugin ABI 99") != std::string::npos);
    CHECK(!k.plugins().add_static(future_entry, &err));
    CHECK(err.find("needs engine API") != std::string::npos);
  }
  {
    Kernel k;
    std::string err;
    CHECK(k.plugins().add_static(orphan_entry, &err));
    CHECK(!k.plugins().start(&err));
    CHECK_EQ(err, std::string("prism.test.orphan depends on missing plugin prism.test.nothere"));
  }
}

TEST_CASE("등록이 실패하면 먼저 올린 플러그인도 내린다") {
  Kernel k;
  k.log().set_sink([](const prism::LogRecord&) {});
  std::string err;
  CHECK(k.plugins().add_static(prism_plugin_v1_entry_prism_test_hello));
  CHECK(k.plugins().add_static(refuse_entry));
  CHECK(!k.plugins().start(&err));
  CHECK_EQ(err, std::string("prism.test.refuse: register_plugin failed with code 5"));
  CHECK(!k.commands().has("hello.echo"));
  for (auto& p : k.plugins().status()) CHECK(!p.active);
}

#if defined(PRISM_TEST_HELLO_LIB)
TEST_CASE("공유 라이브러리 플러그인을 dlopen으로 연다") {
  Kernel k;
  std::string err;
  CHECK(k.plugins().add_library(PRISM_TEST_HELLO_LIB, &err));
  CHECK_EQ(err, std::string());
  CHECK(k.plugins().start(&err));
  auto echo = k.commands().call("hello.echo", "[1,2]");
  CHECK(echo.ok);
  CHECK_EQ(echo.json, std::string("[1,2]"));
  auto st = k.plugins().status();
  CHECK_EQ(st.size(), size_t(1));
  if (!st.empty()) CHECK_EQ(st[0].source, std::string(PRISM_TEST_HELLO_LIB));
  CHECK(!k.plugins().add_library("/nonexistent/plugin.so", &err));
}
#endif
