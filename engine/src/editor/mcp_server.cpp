#include "prism/editor/mcp_server.hpp"

#include <array>
#include <istream>
#include <ostream>

namespace prism::editor {
namespace {

constexpr std::array<const char*, 3> kProtocols = {"2025-06-18", "2025-03-26", "2024-11-05"};

Json text_content(std::string text) {
  Json c = Json::object();
  c.set("type", "text");
  c.set("text", std::move(text));
  Json arr = Json::array();
  arr.push(std::move(c));
  return arr;
}

std::string reply(const Json& id, Json result) {
  Json m = Json::object();
  m.set("jsonrpc", "2.0");
  m.set("id", id);
  m.set("result", std::move(result));
  return m.stringify();
}

std::string fail(const Json& id, int code, std::string message) {
  Json e = Json::object();
  e.set("code", double(code));
  e.set("message", std::move(message));
  Json m = Json::object();
  m.set("jsonrpc", "2.0");
  m.set("id", id);
  m.set("error", std::move(e));
  return m.stringify();
}

}  // namespace

McpServer::McpServer(Editor& editor) : editor_(editor) {}

Json McpServer::tools() const {
  Json list = Json::array();
  for (auto& m : editor_.commands()) {
    if (m.human_only) continue;  // 사람만 부르는 명령은 도구로 내놓지 않는다
    Json t = Json::object();
    t.set("name", Commands::tool_name(m.name));
    t.set("title", m.title);
    std::string desc = m.description;
    if (!m.irreversible.empty()) desc += " (되돌릴 수 없음: " + m.irreversible + ". confirm: true가 있어야 돈다)";
    t.set("description", desc);
    t.set("inputSchema", strip_extensions(m.schema));
    Json ann = Json::object();
    ann.set("title", m.title);
    ann.set("readOnlyHint", m.readonly);
    ann.set("destructiveHint", !m.irreversible.empty());
    t.set("annotations", std::move(ann));
    list.push(std::move(t));
  }
  return list;
}

std::string McpServer::tools_changed_notification() const {
  if (!initialized_) return {};
  return R"J({"jsonrpc":"2.0","method":"notifications/tools/list_changed"})J";
}

std::string McpServer::handle(std::string_view line) {
  const std::string text(line);
  if (!Json::valid(text)) return fail(nullptr, -32700, "JSON이 아님");
  const Json msg = Json::parse(text);
  if (!msg.is_obj()) return fail(nullptr, -32600, "요청 꼴이 아님");
  const bool has_id = msg.has("id");
  const Json id = msg["id"];
  const std::string method = msg.str("method");
  const Json& params = msg["params"];

  if (method == "initialize") {
    const std::string asked = params.str("protocolVersion");
    std::string version = kProtocols[0];
    for (auto* p : kProtocols)
      if (asked == p) version = p;
    initialized_ = true;
    editor_.mcp().transport = "stdio";
    editor_.mcp().client = params["clientInfo"].str("name", "알 수 없음");
    Json r = Json::object();
    r.set("protocolVersion", version);
    r.set("capabilities", Json::parse(R"J({"tools":{"listChanged":true}})J"));
    r.set("serverInfo", Json::parse(R"J({"name":"prism-engine","title":"Prism Engine","version":"0.2.0"})J"));
    r.set("instructions",
          "Prism Engine 에디터의 명령을 그대로 도구로 쓴다. 바꾼 것은 사람의 실행 취소 기록에 남고(edit_undo로 되돌림), "
          "여러 단계를 한 번에 되돌릴 수 있게 하려면 edit_batch로 묶는다. 도움말은 help_docs. "
          "화면 없는 이 서버에는 3D 뷰 명령(view_*, perf_flythrough_*: 카메라, 화면 저장, 요소 고르기)이 없다. "
          "그것은 켜진 에디터에 붙은 mcp/server.mjs로 쓴다.");
    return has_id ? reply(id, std::move(r)) : std::string();
  }
  if (method == "ping") return has_id ? reply(id, Json::object()) : std::string();
  if (method.rfind("notifications/", 0) == 0) return {};
  if (!has_id) return {};
  if (method == "tools/list") {
    Json r = Json::object();
    r.set("tools", tools());
    return reply(id, std::move(r));
  }
  if (method == "tools/call") {
    const std::string tool = params.str("name");
    std::string command;
    for (auto& m : editor_.commands())
      if (Commands::tool_name(m.name) == tool) command = m.name;
    Json r = Json::object();
    if (command.empty()) {
      r.set("isError", true);
      r.set("content", text_content(tool + ": 없는 도구"));
      return reply(id, std::move(r));
    }
    const Json args = params["arguments"].is_obj() ? params["arguments"] : Json::object();
    if (tick) tick();
    CommandResult res = editor_.call(command, args.stringify(), "mcp");
    // x-follow: 프레임을 돌려야 끝나는 명령(화면 저장)은 뒤따르는 명령이 until을 참으로 줄 때까지 기다린다
    if (res.ok && tick)
      if (auto m = editor_.meta(command); m && m->schema["x-follow"].is_obj()) {
        const Json& f = m->schema["x-follow"];
        const Json first = Json::valid(res.json) ? Json::parse(res.json) : Json::object();
        Json fargs = Json::object();
        if (f["args"].is_obj())
          for (const auto& [to, from] : f["args"].obj())
            if (from.is_str() && first.has(from.as_str())) fargs.set(to, first[from.as_str()]);
        const int frames = int(f.num("frames", 120));
        for (int i = 0; i < frames; ++i) {
          tick();
          CommandResult fr = editor_.call(f.str("command"), fargs.stringify(), "mcp");
          if (!fr.ok) {
            res = fr;
            break;
          }
          if (Json::valid(fr.json) && Json::parse(fr.json).flag(f.str("until", "ready"), false)) {
            res = fr;
            break;
          }
        }
      }
    if (!res.ok) {
      r.set("isError", true);
      r.set("content", text_content(res.error));
      return reply(id, std::move(r));
    }
    Json v = Json::valid(res.json) ? Json::parse(res.json) : Json(nullptr);
    if (v.is_obj() && v["data"].is_str() && v.str("mimeType").rfind("image/", 0) == 0) {
      // 그림(view.screenshot.get): MCP image 내용으로 내고, 나머지 값은 글로 붙인다
      Json img = Json::object();
      img.set("type", "image");
      img.set("data", v.str("data"));
      img.set("mimeType", v.str("mimeType"));
      Json rest = Json::object();
      for (const auto& [k, x] : v.obj())
        if (k != "data") rest.set(k, x);
      Json content = Json::array();
      content.push(std::move(img));
      content.push(text_content(rest.stringify()).arr()[0]);
      r.set("content", std::move(content));
      return reply(id, std::move(r));
    }
    r.set("content", text_content(res.json));
    if (v.is_obj()) r.set("structuredContent", std::move(v));
    return reply(id, std::move(r));
  }
  return fail(id, -32601, "모르는 메서드: " + method);
}

int McpServer::run(std::istream& in, std::ostream& out) {
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    const std::string r = handle(line);
    if (!r.empty()) out << r << '\n' << std::flush;
  }
  return 0;
}

}  // namespace prism::editor
