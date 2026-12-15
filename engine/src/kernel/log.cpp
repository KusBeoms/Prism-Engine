#include "prism/kernel/log.hpp"

#include <cstdio>

namespace prism {

namespace {
const char* level_name(PrismLogLevel level) {
  switch (level) {
    case PRISM_LOG_DEBUG: return "debug";
    case PRISM_LOG_INFO: return "info";
    case PRISM_LOG_WARN: return "warn";
    case PRISM_LOG_ERROR: return "error";
  }
  return "?";
}
}  // namespace

Log::Log() {
  sink_ = [](const LogRecord& r) {
    std::fprintf(stderr, "[%s] %s: %s\n", level_name(r.level), r.plugin.c_str(), r.message.c_str());
  };
}

void Log::set_sink(Sink sink) { sink_ = std::move(sink); }

void Log::write(PrismLogLevel level, std::string_view plugin, std::string_view message) const {
  if (level < min_level_ || !sink_) return;
  sink_(LogRecord{level, std::string(plugin), std::string(message)});
}

}  // namespace prism
