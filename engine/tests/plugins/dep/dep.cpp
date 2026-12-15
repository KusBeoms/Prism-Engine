// 시험용 플러그인: prism.test.hello에 기대는 플러그인. 등록 순서 테스트에 쓴다.
#include "prism/plugin_abi.h"

namespace {

const PrismHostApiV1* g_api = nullptr;

int32_t ok(void*, const char*, PrismCommandCtx* ctx) {
  g_api->command_result(ctx, "\"dep\"");
  return 0;
}

int32_t reg(const PrismHostApiV1* host, void** out) {
  g_api = host;
  PrismCommandDesc c = {"dep.ok", "의존 플러그인이 올라왔는지 확인", "{\"type\":\"object\"}", ok, nullptr};
  *out = nullptr;
  return host->register_command(host->host, &c);
}

const char* const kDeps[] = {"prism.test.hello"};
const PrismPluginV1 kDesc = {PRISM_PLUGIN_ABI_V1, "prism.test.dep", "1.0.0", 1, kDeps, 1, reg, nullptr};

}  // namespace

extern "C" PRISM_PLUGIN_ENTRY(prism_test_dep) { return &kDesc; }
