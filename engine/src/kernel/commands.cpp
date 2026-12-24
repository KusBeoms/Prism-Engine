#include "prism/kernel/commands.hpp"

#include <chrono>
#include <cstdio>

struct PrismCommandCtx {
  std::string result;
  std::string error;
  bool has_result = false;
  bool has_error = false;
};

namespace prism {

bool Commands::valid_name(std::string_view name) {
  if (name.empty() || name.front() == '.' || name.back() == '.') return false;
  bool dot = false;
  char prev = 0;
  for (char c : name) {
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.';
    if (!ok) return false;
    if (c == '.') {
      if (prev == '.') return false;
      dot = true;
    }
    prev = c;
  }
  return dot;
}

int Commands::add(const PrismCommandDesc& desc, std::string_view plugin) {
  if (!desc.name || !valid_name(desc.name)) return -1;
  if (!desc.fn) return -3;
  std::string name = desc.name;
  if (entries_.count(name)) return -2;
  Entry e;
  e.info.name = name;
  e.info.description = desc.description ? desc.description : "";
  e.info.schema_json = desc.schema_json && *desc.schema_json ? desc.schema_json : "{\"type\":\"object\"}";
  e.info.plugin = std::string(plugin);
  e.fn = desc.fn;
  e.user = desc.user;
  e.announce = e.info.schema_json.find("\"x-readonly\":true") == std::string::npos;
  entries_.emplace(std::move(name), std::move(e));
  ++revision_;
  return 0;
}

bool Commands::info(std::string_view name, CommandInfo& out) const {
  auto it = entries_.find(name);
  if (it == entries_.end()) return false;
  out = it->second.info;
  return true;
}

bool Commands::has(std::string_view name) const { return entries_.find(name) != entries_.end(); }

Commands::Scope::Scope(const Commands& commands, std::string_view name) : c_(commands) {
  if (c_.depth_++ > 0) return;
  name_ = name;
  if (c_.watch_) {
    auto it = c_.entries_.find(name);
    told_ = it != c_.entries_.end() && it->second.announce;
    if (told_) c_.watch_(name_.c_str(), -1);
  }
  t0_ = std::chrono::steady_clock::now();
}

Commands::Scope::~Scope() {
  if (--c_.depth_ > 0) return;
  const auto now = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(now - t0_).count();
  const bool slow = ms >= c_.slow_ms_;
  if (slow) {
    // 명령이 도는 사이 목록이 바뀔 수 있어 다시 찾는다
    if (auto it = c_.entries_.find(name_); it != c_.entries_.end()) it->second.announce = true;
    if (c_.slow_.size() >= kSlowKept) c_.slow_.pop_front();
    c_.slow_.push_back({name_, ms, now});
  }
  if (c_.watch_ && (told_ || slow)) c_.watch_(name_.c_str(), ms);
}

CommandResult Commands::call(std::string_view name, std::string_view args_json) const {
  CommandResult out;
  auto it = entries_.find(name);
  if (it == entries_.end()) {
    out.error = "unknown command: " + std::string(name);
    return out;
  }
  const Scope scope(*this, name);
  PrismCommandCtx ctx;
  std::string args(args_json.empty() ? std::string_view("{}") : args_json);
  const auto t0 = std::chrono::steady_clock::now();
  int32_t rc = it->second.fn(it->second.user, args.c_str(), &ctx);
  PluginTime& pt = times_[it->second.info.plugin];
  pt.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  ++pt.calls;
  if (rc != 0 || ctx.has_error) {
    out.error = ctx.has_error ? ctx.error : "command failed with code " + std::to_string(rc);
    return out;
  }
  out.ok = true;
  out.json = ctx.has_result ? ctx.result : "null";
  return out;
}

std::vector<CommandInfo> Commands::list() const {
  std::vector<CommandInfo> out;
  out.reserve(entries_.size());
  for (auto& [_, e] : entries_) out.push_back(e.info);
  return out;
}

void Commands::remove_plugin(std::string_view plugin) {
  for (auto it = entries_.begin(); it != entries_.end();) {
    if (it->second.info.plugin == plugin) {
      it = entries_.erase(it);
      ++revision_;
    } else {
      ++it;
    }
  }
}

std::string Commands::tool_name(std::string_view command) {
  std::string s(command);
  for (char& c : s)
    if (c == '.') c = '_';
  return s;
}

std::string Commands::list_json() const {
  std::string s = "[";
  bool first = true;
  for (auto& [_, e] : entries_) {
    if (!first) s += ',';
    first = false;
    s += "{\"name\":" + json_quote(e.info.name) + ",\"tool\":" + json_quote(tool_name(e.info.name)) +
         ",\"description\":" + json_quote(e.info.description) + ",\"plugin\":" + json_quote(e.info.plugin) +
         ",\"schema\":" + e.info.schema_json + "}";
  }
  s += ']';
  return s;
}

std::string json_quote(std::string_view in) {
  std::string s = "\"";
  for (unsigned char c : in) {
    switch (c) {
      case '"': s += "\\\""; break;
      case '\\': s += "\\\\"; break;
      case '\n': s += "\\n"; break;
      case '\r': s += "\\r"; break;
      case '\t': s += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", c);
          s += buf;
        } else {
          s += static_cast<char>(c);
        }
    }
  }
  s += '"';
  return s;
}

}  // namespace prism

// 호스트 API가 쓰는 결과 상자 함수 (plugins.cpp에서 함수 표에 넣는다).
namespace prism::detail {
void command_result(PrismCommandCtx* ctx, const char* json) {
  if (!ctx) return;
  ctx->result = json ? json : "null";
  ctx->has_result = true;
}
void command_error(PrismCommandCtx* ctx, const char* message) {
  if (!ctx) return;
  ctx->error = message ? message : "error";
  ctx->has_error = true;
}
}  // namespace prism::detail
