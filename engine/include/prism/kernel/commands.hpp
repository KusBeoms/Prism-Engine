// 명령 층: 엔진 상태를 바꾸는 모든 일은 이름 있는 명령으로 한다.
// 에디터(사람)와 MCP(에이전트)가 같은 명령을 같은 JSON 인자로 부른다.
// 인자와 결과는 JSON 문자열이고, 핫 패스에서는 부르지 않는다.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "prism/plugin_abi.h"

namespace prism {

struct CommandInfo {
  std::string name;
  std::string description;
  std::string schema_json;
  std::string plugin;  // 등록한 플러그인 이름 (커널이면 "prism.kernel")
};

// 플러그인 하나가 명령에 쓴 CPU 시간 (reset_times부터)
struct PluginTime {
  double ms = 0;
  uint64_t calls = 0;
};

struct CommandResult {
  bool ok = false;
  std::string json;   // ok일 때 결과 JSON (없으면 "null")
  std::string error;  // 실패 사유
};

class Commands {
public:
  // 이름 규칙: 'scope.verb'처럼 점 하나 이상, 영문·숫자·점만, '_' 금지.
  static bool valid_name(std::string_view name);

  // 0이면 성공, -1 이름 규칙 위반, -2 이미 있음, -3 함수 없음.
  int add(const PrismCommandDesc& desc, std::string_view plugin);
  bool has(std::string_view name) const;
  // 명령 하나의 정보 (없으면 false)
  bool info(std::string_view name, CommandInfo& out) const;
  CommandResult call(std::string_view name, std::string_view args_json) const;
  std::vector<CommandInfo> list() const;
  // 플러그인이 내려갈 때 그 플러그인의 명령을 지운다.
  void remove_plugin(std::string_view plugin);
  // 명령이 더해지거나 빠질 때마다 커진다 (에디터가 명령 패널을 다시 볼 때)
  uint64_t revision() const { return revision_; }

  // MCP 도구 이름: '.'을 '_'로 바꾼 것 ('scene.list' -> 'scene_list').
  static std::string tool_name(std::string_view command);
  // 목록을 JSON 배열로: [{"name","tool","description","plugin","schema"}...]
  std::string list_json() const;

  // 플러그인별 명령 CPU 시간 (명령을 부를 때마다 잰다). 키는 플러그인 이름.
  const std::map<std::string, PluginTime, std::less<>>& times() const { return times_; }
  void reset_times() { times_.clear(); }

private:
  struct Entry {
    CommandInfo info;
    PrismCommandFn fn;
    void* user;
  };
  std::map<std::string, Entry, std::less<>> entries_;
  uint64_t revision_ = 0;
  mutable std::map<std::string, PluginTime, std::less<>> times_;
};

// JSON 문자열 값으로 쓸 수 있게 따옴표와 제어 문자를 이스케이프한다.
std::string json_quote(std::string_view s);

// 엔진 안(C++)에서 등록한 명령이 결과나 오류를 돌려줄 때 쓴다(플러그인은 host 함수 표로 같은 일을 한다).
namespace detail {
void command_result(PrismCommandCtx* ctx, const char* json);
void command_error(PrismCommandCtx* ctx, const char* message);
}  // namespace detail

}  // namespace prism
