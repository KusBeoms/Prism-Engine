#include "host_protocol.hpp"

#include <array>
#include <cstdio>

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
std::array<uint8_t, 16> frame_head(uint32_t seq, uint32_t w, uint32_t h) {
  const uint32_t head[4] = {0x4d465250u /* "PRFM" */, seq, w, h};
  std::array<uint8_t, 16> bytes{};
  for (size_t i = 0; i < 16; ++i) bytes[i] = static_cast<uint8_t>(head[i / 4] >> (8 * (i % 4)));
  return bytes;
}

}  // namespace

bool Host::write_frame(const std::string& path, uint32_t seq, uint32_t w, uint32_t h, std::span<const uint8_t> rgba, std::string* why) {
  // 있던 파일을 줄이지 않고 덮어쓴다: 자리를 다시 잡지 않아 빠르다. 읽는 쪽은 머리의 크기만큼만 읽는다
  // 윈도우의 T: 잠깐 쓰는 파일이라 되도록 메모리에만 두라는 표시
#if defined(_WIN32)
  std::FILE* o = std::fopen(path.c_str(), "r+bT");
  if (!o) o = std::fopen(path.c_str(), "wbT");
#else
  std::FILE* o = std::fopen(path.c_str(), "r+b");
  if (!o) o = std::fopen(path.c_str(), "wb");
#endif
  if (!o) {
    *why = "그림 파일을 열 수 없음: " + path;
    return false;
  }
  std::setvbuf(o, nullptr, _IONBF, 0);
  const auto head = frame_head(seq, w, h);
  bool ok = std::fwrite(head.data(), 1, 16, o) == 16 && std::fwrite(rgba.data(), 1, rgba.size(), o) == rgba.size();
  ok = std::fclose(o) == 0 && ok;
  if (!ok) {
    *why = "그림 파일에 쓰지 못함: " + path;
    return false;
  }
  return true;
}

bool Host::is_frame(const std::string& line) {
  const size_t at = line.find(',');
  return at != std::string::npos && line.compare(at + 1, 9, "\"frame\":{") == 0;
}

std::string Host::handle(const std::string& line, Frame* frame) {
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
    if (frame) frame->asked = true;
    if (drawing_) return fail(id, "앞 그림을 아직 그리는 중");
    if (m["input"].is_arr() && renderer_)
      for (const Json& e : m["input"].arr())
        if (e.is_obj()) renderer_->input(e);
    if (!renderer_) {
      if (engine_.tick) engine_.tick();
      return fail(id, "그림을 그릴 장치가 없음 (그래픽 장치를 찾지 못함)");
    }
    const Json& f = m["frame"];
    const float w = float(f.num("width", 1280)), h = float(f.num("height", 720));
    if (!(w >= 1 && h >= 1 && w <= 16384 && h <= 16384)) return fail(id, "크기가 맞지 않음");
    std::string why;
    width_ = w;
    height_ = h;
    ratio_ = float(f.num("ratio", 1));
    if (!renderer_->begin(w, h, ratio_, float(f.num("dt", 1.0 / 60.0)), &why)) return fail(id, why);
    drawing_ = true;
    repeating_ = false;
    frame_id_ = id;
    if (!frame) return finish_frame();
    frame->pending = true;
    return {};
  }
  if (m.flag("quit", false)) {
    done_ = true;
    carried_ = m.flag("carried", false);
    return reply(id, "{\"ok\":true}");
  }
  return fail(id, "모르는 요청");
}

bool Host::repeat_frame() {
  if (!renderer_ || drawing_ || width_ <= 0) return false;
  std::string why;
  if (!renderer_->begin(width_, height_, ratio_, 0, &why)) return false;
  drawing_ = repeating_ = true;
  return true;
}

std::string Host::finish_frame() {
  drawing_ = false;
  uint32_t pw = 0, ph = 0;
  std::string why;
  if (repeating_) {
    repeating_ = false;
    renderer_->finish([](uint32_t, uint32_t, std::span<const uint8_t>) { return true; }, &why);
    if (engine_.tick) engine_.tick();
    return {};
  }
  const auto sink = [&](uint32_t w, uint32_t h, std::span<const uint8_t> rgba) {
    pw = w;
    ph = h;
    ++seq_;
    if (frame_sink_) {
      if (frame_sink_(frame_head(seq_, w, h), rgba)) return true;
      why = "그림을 보내지 못함";
      return false;
    }
    return frame_path_.empty() || write_frame(frame_path_ + (seq_ & 1 ? ".1" : ".0"), seq_, w, h, rgba, &why);
  };
  if (!renderer_->finish(sink, &why)) return fail(frame_id_, why);
  if (engine_.tick) engine_.tick();
  Json r = Json::object();
  r.set("ok", true);
  r.set("seq", double(seq_));
  r.set("width", double(pw));
  r.set("height", double(ph));
  return reply(frame_id_, r.stringify());
}

}  // namespace prism::host
