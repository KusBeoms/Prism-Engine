#include "host_protocol.hpp"

#include <fstream>

namespace prism::host {
namespace {

// 한 줄 JSON 프로토콜이라 답에 줄바꿈이 있으면 안 된다. 명령 스키마 글(원시 문자열)에는 줄바꿈이 있으므로 다시 쓴다
std::string one_line(const std::string& body) {
  if (body.find_first_of("\r\n") == std::string::npos) return body;
  return Json::valid(body) ? Json::parse(body).stringify() : Json(body).stringify();
}
std::string reply(const Json& id, const std::string& body) { return "{\"id\":" + id.stringify() + ",\"reply\":" + one_line(body) + "}"; }
std::string fail(const Json& id, const std::string& why) {
  Json r = Json::object();
  r.set("ok", false);
  r.set("error", why);
  return reply(id, r.stringify());
}

}  // namespace

bool Host::write_frame(const std::string& path, uint32_t seq, uint32_t w, uint32_t h, std::span<const uint8_t> rgba, std::string* why) {
  std::ofstream o(path, std::ios::binary | std::ios::trunc);
  if (!o) {
    *why = "그림 파일을 열 수 없음: " + path;
    return false;
  }
  const uint32_t head[4] = {0x4d465250u /* "PRFM" */, seq, w, h};
  for (uint32_t v : head) {
    const char b[4] = {char(v & 0xff), char((v >> 8) & 0xff), char((v >> 16) & 0xff), char((v >> 24) & 0xff)};
    o.write(b, 4);
  }
  o.write(reinterpret_cast<const char*>(rgba.data()), std::streamsize(rgba.size()));
  if (!o) {
    *why = "그림 파일에 쓰지 못함: " + path;
    return false;
  }
  return true;
}

std::string Host::handle(const std::string& line) {
  if (!Json::valid(line)) return fail(nullptr, "JSON이 아님");
  const Json m = Json::parse(line);
  if (!m.is_obj()) return fail(nullptr, "객체가 아님");
  const Json id = m["id"];
  if (m.has("call")) {
    const std::string args = m["args"].is_obj() ? m["args"].stringify() : "{}";
    return reply(id, engine_.call(m.str("call"), args, m.str("origin", "editor")));
  }
  if (m.flag("list", false)) return reply(id, engine_.list());
  if (m.flag("changes", false)) {
    const std::string c = engine_.changes();
    return reply(id, c.empty() ? "null" : c);
  }
  if (m["frame"].is_obj()) {
    if (m["input"].is_arr() && renderer_)
      for (const Json& e : m["input"].arr())
        if (e.is_obj()) renderer_->input(e);
    if (!renderer_) {
      if (engine_.tick) engine_.tick();
      return fail(id, "그림을 그릴 장치가 없음 (Vulkan 장치를 찾지 못함)");
    }
    const Json& f = m["frame"];
    const float w = float(f.num("width", 1280)), h = float(f.num("height", 720));
    if (!(w >= 1 && h >= 1 && w <= 16384 && h <= 16384)) return fail(id, "크기가 맞지 않음");
    uint32_t pw = 0, ph = 0;
    std::string why;
    if (!renderer_->frame(w, h, float(f.num("ratio", 1)), float(f.num("dt", 1.0 / 60.0)), &pixels_, &pw, &ph, &why))
      return fail(id, why);
    if (engine_.tick) engine_.tick();
    ++seq_;
    if (!frame_path_.empty() && !write_frame(frame_path_, seq_, pw, ph, pixels_, &why)) return fail(id, why);
    Json r = Json::object();
    r.set("ok", true);
    r.set("seq", double(seq_));
    r.set("width", double(pw));
    r.set("height", double(ph));
    return reply(id, r.stringify());
  }
  if (m.flag("quit", false)) {
    done_ = true;
    return reply(id, "{\"ok\":true}");
  }
  return fail(id, "모르는 요청");
}

}  // namespace prism::host
