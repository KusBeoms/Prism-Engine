#include "prism/kernel/kernel.hpp"

#include <cstdlib>
#include <cstring>

namespace prism::detail {
void command_result(PrismCommandCtx* ctx, const char* json);
}

namespace prism {

namespace {

Kernel* g_current = nullptr;

int32_t cmd_plugins(void* user, const char*, PrismCommandCtx* ctx) {
  auto* k = static_cast<Kernel*>(user);
  std::string json = k->plugins().status_json();
  detail::command_result(ctx, json.c_str());
  return 0;
}

int32_t cmd_commands(void* user, const char*, PrismCommandCtx* ctx) {
  auto* k = static_cast<Kernel*>(user);
  detail::command_result(ctx, k->commands().list_json().c_str());
  return 0;
}

}  // namespace

Kernel::Kernel() : plugins_(std::make_unique<Plugins>(*this)) {
  static const char* kPlugins = R"J({"type":"object","x-readonly":true,"properties":{},"additionalProperties":false,
    "x-result":{"type":"array","items":{"type":"object","properties":{
      "name":{"type":"string","title":"이름"},"version":{"type":"string","title":"버전"},"source":{"type":"string","title":"붙은 방식"},
      "active":{"type":"boolean","title":"켜짐"},"enabled":{"type":"boolean","title":"켜기 설정"},
      "engine_api":{"type":"integer","title":"엔진 API 버전"},"depends":{"type":"array","title":"의존 플러그인","items":{"type":"string"}},
      "commands":{"type":"array","title":"등록한 명령","items":{"type":"string"}}}}}})J";
  static const char* kCommands = R"J({"type":"object","x-readonly":true,"properties":{},"additionalProperties":false,
    "x-result":{"type":"array","items":{"type":"object","properties":{
      "name":{"type":"string","title":"명령"},"tool":{"type":"string","title":"MCP 도구"},"description":{"type":"string","title":"설명"},
      "plugin":{"type":"string","title":"플러그인"},"schema":{"title":"입력 칸 정의"}}}}})J";
  commands_.add({"kernel.plugins", "올라온 플러그인 목록(이름, 버전, 출처, 활성)", kPlugins, cmd_plugins, this},
                "prism.kernel");
  commands_.add({"kernel.commands", "등록된 명령 목록(이름, MCP 도구 이름, 설명, 플러그인, 입력 스키마)", kCommands,
                 cmd_commands, this},
                "prism.kernel");
  g_current = this;
}

Kernel::~Kernel() {
  plugins_->stop();
  if (g_current == this) g_current = nullptr;
}

void Kernel::frame() { bus_.dispatch(); }

CommandResult Kernel::call(std::string_view name, std::string_view args_json, std::string_view origin) {
  if (router_) return router_(name, args_json, origin);
  return commands_.call(name, args_json);
}

Kernel* Kernel::current() { return g_current; }

}  // namespace prism

// --- C로 내보내는 함수: 에디터, MCP 다리, 웹의 JS가 부른다 ---

namespace {
char* dup(const std::string& s) {
  char* p = static_cast<char*>(std::malloc(s.size() + 1));
  if (p) std::memcpy(p, s.c_str(), s.size() + 1);
  return p;
}
}  // namespace

extern "C" char* prism_command_call(const char* name, const char* args_json) {
  return prism_command_call_as(name, args_json, "api");
}

extern "C" char* prism_command_call_as(const char* name, const char* args_json, const char* origin) {
  prism::Kernel* k = prism::Kernel::current();
  if (!k) return dup("{\"ok\":false,\"error\":\"no kernel\"}");
  prism::CommandResult r = k->call(name ? name : "", args_json && *args_json ? args_json : "{}", origin ? origin : "api");
  if (r.ok) return dup("{\"ok\":true,\"result\":" + r.json + "}");
  return dup("{\"ok\":false,\"error\":" + prism::json_quote(r.error) + "}");
}

extern "C" char* prism_command_list(void) {
  prism::Kernel* k = prism::Kernel::current();
  return dup(k ? k->commands().list_json() : "[]");
}

extern "C" void prism_string_free(char* s) { std::free(s); }
