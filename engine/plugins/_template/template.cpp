// 새 플러그인의 틀. plugin.scaffold 명령(에디터: 플러그인 관리 > 새 플러그인)이 이 폴더를 복사하고
// 'prism.template', 'prism_template', 'template.'을 새 이름으로 바꾼다.
//
// 플러그인이 하는 일은 명령 등록뿐이다. 등록한 명령은 그대로
//  - 에디터의 명령 팔레트·메뉴·인스펙터 입력 칸이 되고 (스키마의 title, x-* 표시를 쓴다)
//  - 같은 이름(점을 밑줄로)과 같은 스키마의 MCP 도구가 된다.
// 상태를 바꾸는 명령은 에디터의 실행 취소 기록에 자동으로 남는다(씬 노드를 바꾼 경우).
// 씬 밖 상태를 바꾸면 스키마에 "x-undo": {"read": 읽는 명령, "write": 쓰는 명령}을 단다.
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "prism/plugin_abi.h"

namespace {

struct State {
  const PrismHostApiV1* host;
  long greeted = 0;  // 다시 불러와도 남는 값 (state_put/state_get)
};

bool has_state_api(const PrismHostApiV1* host) {
  return host->struct_size >= offsetof(PrismHostApiV1, state_get) + sizeof(host->state_get);
}

// 아주 작은 인자 읽기: {"name":"..."}에서 name 값을 꺼낸다. 큰 플러그인은 JSON 라이브러리를 쓴다.
std::string read_name(const char* args) {
  const char* p = args ? std::strstr(args, "\"name\"") : nullptr;
  if (!p) return "세계";
  p = std::strchr(p + 6, '"');
  if (!p) return "세계";
  const char* end = std::strchr(p + 1, '"');
  return end ? std::string(p + 1, end) : "세계";
}

int32_t hello(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* s = static_cast<State*>(user);
  s->greeted += 1;
  const std::string text = "안녕, " + read_name(args) + "! (" + std::to_string(s->greeted) + "번째)";
  const std::string json = "{\"message\":\"" + text + "\",\"count\":" + std::to_string(s->greeted) + "}";
  s->host->command_result(ctx, json.c_str());
  return 0;
}

int32_t reg(const PrismHostApiV1* host, void** out) {
  auto* s = new State{host};
  if (has_state_api(host))
    if (const char* v = host->state_get(host->host, "greeted")) s->greeted = std::strtol(v, nullptr, 10);
  static const char* kHelloSchema = R"J({
    "type":"object","title":"인사하기","x-readonly":true,"x-group":"template","x-panel":"인사","additionalProperties":false,
    "properties":{"name":{"type":"string","maxLength":40,"title":"이름","default":"세계"}},
    "x-result":{"type":"object","properties":{"message":{"type":"string","title":"인사말"},"count":{"type":"integer","title":"몇 번째"}}}})J";
  PrismCommandDesc cmd = {"template.hello", "인사말을 돌려준다. 몇 번째 인사인지 센다(다시 불러와도 이어서 센다)",
                          kHelloSchema, hello, s};
  if (host->register_command(host->host, &cmd) != 0) {
    delete s;
    return 1;
  }
  *out = s;
  return 0;
}

void shutdown(void* state) {
  auto* s = static_cast<State*>(state);
  if (has_state_api(s->host)) s->host->state_put(s->host->host, "greeted", std::to_string(s->greeted).c_str());
  delete s;
}

const PrismPluginV1 kDesc = {PRISM_PLUGIN_ABI_V1, "prism.template", "0.1.0", 2, nullptr, 0, reg, shutdown};

}  // namespace

extern "C" PRISM_PLUGIN_ENTRY(prism_template) { return &kDesc; }
