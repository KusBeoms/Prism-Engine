// QuickJS로 게임 스크립트를 돌리는 실행기. 파일은 플러그인(script.cpp)이 들고 있고, 엔진과는 prism/game_abi.h로만 만난다.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "prism/city/json.hpp"
#include "prism/game_abi.h"
#include "prism/net_abi.h"
#include "debugger.hpp"

namespace prism::script {

// 스크립트가 부를 수 있는 엔진 명령인가. 파일·프로젝트·플레이를 바꾸는 명령과 경로가 든 인자는 막는다
bool command_allowed(const std::string& name, const std::string& args_json, std::string* why);

struct Failure {
  uint64_t node = 0;
  std::string message;
};

class Runner {
public:
  // 파일 이름(player.ts) → 돌릴 JS. 없으면 nullptr
  using Source = std::function<const std::string*(const std::string& path)>;
  // points가 비어 있지 않으면 디버그로 읽는다. 게임이 도는 동안 살아 있어야 한다
  Runner(const PrismGameHostV1* host, Source source, const std::string& input_table, const Breakpoints* points = nullptr, const PrismNetV1* net = nullptr);
  ~Runner();
  Runner(const Runner&) = delete;
  Runner& operator=(const Runner&) = delete;

  int start();  // 붙은 스크립트 수
  void fixed_update(double dt);
  void contacts(const PrismGameContact* list, uint32_t count);
  void anim_events(const PrismGameAnimEvent* list, uint32_t count);
  void update(double dt);
  void event(const std::string& name, const std::string& data_json);  // 다음 update에서 전한다
  void stop();

  const std::vector<Failure>& failures() const;
  int scripts() const;
  double frame_ms() const;  // 지난 프레임에 스크립트가 쓴 시간
  Debugger* debugger();     // 중단점 없이 시작했으면 nullptr
  size_t memory() const;    // JS 메모리 (바이트)

private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

}  // namespace prism::script
