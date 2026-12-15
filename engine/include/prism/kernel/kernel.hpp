// 커널: 로그, 명령 층, 메시지 버스, 플러그인 로더를 하나로 묶는다.
// 커널 자신도 명령 몇 개(kernel.plugins, kernel.commands)를 등록한다.
#pragma once

#include <memory>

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

  // 한 프레임의 커널 일: 쌓인 토픽 메시지를 전달한다.
  void frame();

  // prism_command_call 같은 C 함수가 쓰는 현재 커널. 마지막으로 만든 커널이 된다.
  static Kernel* current();

private:
  Log log_;
  Commands commands_;
  Bus bus_;
  std::unique_ptr<Plugins> plugins_;
};

}  // namespace prism
