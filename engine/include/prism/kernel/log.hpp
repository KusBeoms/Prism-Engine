// 로그: 레벨과 플러그인 이름을 붙여 한 곳으로 모은다. 기본은 stderr, 테스트는 싱크를 바꿔 끼운다.
#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "prism/plugin_abi.h"

namespace prism {

struct LogRecord {
  PrismLogLevel level;
  std::string plugin;
  std::string message;
};

class Log {
public:
  using Sink = std::function<void(const LogRecord&)>;

  Log();
  void set_sink(Sink sink);
  void set_min_level(PrismLogLevel level) { min_level_ = level; }
  void write(PrismLogLevel level, std::string_view plugin, std::string_view message) const;

private:
  Sink sink_;
  PrismLogLevel min_level_ = PRISM_LOG_INFO;
};

}  // namespace prism
