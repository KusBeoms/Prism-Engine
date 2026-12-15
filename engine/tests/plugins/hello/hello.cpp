// 시험용 플러그인: 명령 두 개와 토픽 구독 하나. 로더와 ABI 테스트에만 쓴다.
#include <cstdio>
#include <string>

#include "prism/plugin_abi.h"

namespace {

struct State {
  const PrismHostApiV1* host;
  uint32_t ping;
  int received = 0;
  int last = 0;
};

int32_t echo(void* user, const char* args, PrismCommandCtx* ctx) {
  // 받은 인자를 그대로 결과로 돌려준다.
  static_cast<State*>(user)->host->command_result(ctx, args);
  return 0;
}

int32_t ping(void* user, const char*, PrismCommandCtx* ctx) {
  auto* s = static_cast<State*>(user);
  int value = 7;
  s->host->publish(s->host->host, s->ping, &value, sizeof value);
  s->host->command_result(ctx, "true");
  return 0;
}

int32_t received(void* user, const char*, PrismCommandCtx* ctx) {
  auto* s = static_cast<State*>(user);
  char buf[64];
  std::snprintf(buf, sizeof buf, "{\"count\":%d,\"last\":%d}", s->received, s->last);
  s->host->command_result(ctx, buf);
  return 0;
}

int32_t fail(void* user, const char*, PrismCommandCtx* ctx) {
  static_cast<State*>(user)->host->command_error(ctx, "hello.fail always fails");
  return 1;
}

void on_ping(void* user, const void* msg, uint32_t size) {
  auto* s = static_cast<State*>(user);
  s->received += 1;
  if (size == sizeof(int)) s->last = *static_cast<const int*>(msg);
}

int32_t reg(const PrismHostApiV1* host, void** out) {
  auto* s = new State{host, host->topic_id(host->host, "hello.ping")};
  static const char* kAny = "{\"type\":\"object\"}";
  PrismCommandDesc cmds[] = {
      {"hello.echo", "인자를 그대로 돌려준다", kAny, echo, s},
      {"hello.ping", "hello.ping 토픽에 7을 보낸다", kAny, ping, s},
      {"hello.received", "받은 ping 수와 마지막 값", kAny, received, s},
      {"hello.fail", "늘 실패한다", kAny, fail, s},
  };
  for (auto& c : cmds)
    if (host->register_command(host->host, &c) != 0) return 1;
  host->subscribe(host->host, s->ping, on_ping, s);
  host->log(host->host, PRISM_LOG_DEBUG, nullptr, "hello up");
  *out = s;
  return 0;
}

void shutdown(void* state) { delete static_cast<State*>(state); }

const PrismPluginV1 kDesc = {PRISM_PLUGIN_ABI_V1, "prism.test.hello", "1.0.0", 1, nullptr, 0, reg, shutdown};

}  // namespace

extern "C" PRISM_PLUGIN_ENTRY(prism_test_hello) { return &kDesc; }
