// 커널: 로그, 명령 층, 메시지 버스, 플러그인 로더를 하나로 묶는다.
// 커널 자신도 명령 몇 개(kernel.plugins, kernel.commands)를 등록한다.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>

#include "prism/kernel/bus.hpp"
#include "prism/kernel/commands.hpp"
#include "prism/kernel/log.hpp"
#include "prism/kernel/plugins.hpp"

namespace prism {

class Kernel {
public:
  Kernel();
  ~Kernel();
  Kernel(const Kernel&) = delete;
  Kernel& operator=(const Kernel&) = delete;

  Log& log() { return log_; }
  Commands& commands() { return commands_; }
  Bus& bus() { return bus_; }
  Plugins& plugins() { return *plugins_; }

  // 명령을 부른다. 라우터(에디터 코어)가 있으면 라우터를 거친다.
  // origin: "editor"(사람), "mcp"(에이전트), "script", "api"(C 함수로 들어온 것)
  CommandResult call(std::string_view name, std::string_view args_json, std::string_view origin = "api");
  using Router = std::function<CommandResult(std::string_view name, std::string_view args, std::string_view origin)>;
  // 에디터 코어가 자기를 끼운다. 라우터 안에서는 commands().call로 실제 명령을 부른다.
  void set_router(Router router) { router_ = std::move(router); }
  bool has_router() const { return static_cast<bool>(router_); }

  // 플러그인 다시 불러오기를 넘어 남는 저장 칸(호스트 API state_put/state_get).
  std::map<std::string, std::string, std::less<>>& plugin_state() { return plugin_state_; }

  // 플러그인이 내놓은 서비스 (호스트 API service_put/service_get): 이름 → C 함수 표
  std::map<std::string, const void*, std::less<>>& services() { return services_; }
  const void* service(std::string_view name) const {
    auto it = services_.find(name);
    return it == services_.end() ? nullptr : it->second;
  }

  // 한 프레임의 커널 일: 쌓인 토픽 메시지를 전달한다.
  void frame();

  // prism_command_call 같은 C 함수가 쓰는 현재 커널. 마지막으로 만든 커널이 된다.
  static Kernel* current();

private:
  Log log_;
  Commands commands_;
  Bus bus_;
  std::map<std::string, const void*, std::less<>> services_;  // plugins_보다 먼저: 내려갈 때 플러그인이 거둔다
  std::unique_ptr<Plugins> plugins_;
  Router router_;
  std::map<std::string, std::string, std::less<>> plugin_state_;
};

}  // namespace prism
