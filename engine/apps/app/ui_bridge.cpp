#include "ui_bridge.hpp"

#include <cmath>
#include <cstdio>

#include "prism/city/json.hpp"

namespace prism::app {

using city::Json;

std::string to_page(std::string_view json_message) {
  // JSON은 JS 식으로도 맞다. 줄 바꿈 문자 U+2028/2029만 옛 엔진에서 문제가 되어 바꾼다
  std::string out = "window.__prism&&window.__prism.receive(";
  for (size_t i = 0; i < json_message.size(); ++i) {
    if (i + 2 < json_message.size() && uint8_t(json_message[i]) == 0xE2 && uint8_t(json_message[i + 1]) == 0x80 &&
        (uint8_t(json_message[i + 2]) == 0xA8 || uint8_t(json_message[i + 2]) == 0xA9)) {
      out += uint8_t(json_message[i + 2]) == 0xA8 ? "\\u2028" : "\\u2029";
      i += 2;
    } else {
      out += json_message[i];
    }
  }
  out += ");";
  return out;
}

std::string UiBridge::on_message(std::string_view text) {
  const std::string body(text);
  if (!Json::valid(body)) return {};  // 페이지가 보낸 글이 깨져도 엔진은 멈추지 않는다
  const Json m = Json::parse(body);
  if (!m.is_obj()) return {};
  ++messages_;
  const std::string type = m.str("type");
  if (type == "call") {
    ++calls_;
    const double id = m.num("id", 0);
    const std::string name = m.str("name");
    std::string reply = "{\"type\":\"result\",\"id\":" + std::to_string((long long)id) + ",";
    if (name.empty()) return to_page(reply + "\"ok\":false,\"error\":\"name이 없음\"}");
    const std::string args = m.has("args") ? m["args"].stringify() : "{}";
    const std::string r = call_(name, args);
    // r = {"ok":true,"result":...} 또는 {"ok":false,"error":"..."} → 앞의 { 를 떼고 이어 붙인다
    if (r.size() < 2 || r.front() != '{') return to_page(reply + "\"ok\":false,\"error\":\"명령 결과를 읽을 수 없음\"}");
    return to_page(reply + r.substr(1));
  }
  if (type == "subscribe") {
    topics_.insert(m.str("topic"));
    if (m.str("topic") == "state") send_all_ = true;
  }
  else if (type == "unsubscribe") topics_.erase(m.str("topic"));
  else if (type == "key") {
    if (on_key && m.str("code").size() <= 32) on_key(m.str("code"), m.flag("down", false));
  } else if (type == "touch" && m["event"].is_arr() && m["event"].size() >= 3 && m["event"][0].is_str()) {
    const Json& e = m["event"];
    auto num = [&](size_t i, double other) { return e.size() > i && e[i].is_num() ? e[i].as_num() : other; };
    if (e[0].as_str() == "action" && e[1].is_str() && on_action) on_action(e[1].as_str(), num(2, 0), int(num(3, 1)));
    if (e[0].as_str() == "move" && on_look) on_look(num(1, 0), num(2, 0));
  } else if (type == "hit") {
    rects_.clear();
    if (m["rects"].is_arr())
      for (const auto& r : m["rects"].arr())
        if (r.is_arr() && r.arr().size() == 4)
          for (const auto& v : r.arr()) rects_.push_back(v.is_num() ? v.as_num() : 0.0);
  }
  return {};
}

std::string UiBridge::frame_topic(double now, const FrameInfo& f) {
  if (!topics_.count("frame") || now - last_sent_ < topic_interval) return {};
  char buf[256];
  std::snprintf(buf, sizeof buf, "{\"frame\":%llu,\"frame_ms\":%.2f,\"fps\":%.1f,\"width\":%u,\"height\":%u}", (unsigned long long)f.frame,
                f.frame_ms, f.frame_ms > 0 ? 1000.0 / f.frame_ms : 0.0, f.width, f.height);
  const std::string payload = buf;
  last_sent_ = now;
  if (payload == last_payload_) return {};
  last_payload_ = payload;
  return to_page("{\"type\":\"topic\",\"topic\":\"frame\",\"data\":" + payload + "}");
}

void UiBridge::on_state(std::string_view text) {
  const std::string body(text);
  if (!Json::valid(body)) return;
  const Json m = Json::parse(body);
  const std::string key = m.str("key");
  if (key.empty()) return;
  values_[key] = m["value"].stringify();
  changed_.insert(key);
}

std::string UiBridge::state_topic() {
  if (!topics_.count("state") || (changed_.empty() && !send_all_)) return {};
  std::string data = "{";
  bool first = true;
  auto add = [&](const std::string& k) {
    const auto it = values_.find(k);
    if (it == values_.end()) return;
    if (!first) data += ',';
    first = false;
    data += Json(k).stringify() + ":" + it->second;
  };
  if (send_all_)
    for (const auto& [k, v] : values_) add(k);
  else
    for (const auto& k : changed_) add(k);
  data += "}";
  changed_.clear();
  send_all_ = false;
  return to_page("{\"type\":\"topic\",\"topic\":\"state\",\"data\":" + data + "}");
}

bool UiBridge::hit(double x, double y) const {
  if (!interactive) return false;
  for (size_t i = 0; i + 3 < rects_.size(); i += 4)
    if (x >= rects_[i] && y >= rects_[i + 1] && x < rects_[i] + rects_[i + 2] && y < rects_[i + 1] + rects_[i + 3]) return true;
  return false;
}

const char* UiBridge::bootstrap_js() {
  // 운영체제 웹뷰마다 메시지 보내는 길이 다르다: 맥 WKWebView는 webkit.messageHandlers.prism,
  // 윈도 WebView2는 chrome.webview.postMessage, 리눅스 WebKitGTK도 webkit.messageHandlers.
  static const std::string js = std::string(R"JS((() => {
  if (window.prism) return;
  const post = (m) => {
    const s = JSON.stringify(m);
    if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.prism) window.webkit.messageHandlers.prism.postMessage(s);
    else if (window.chrome && window.chrome.webview) window.chrome.webview.postMessage(s);
  };
  let seq = 0;
  const waiting = new Map();
  const subs = new Map();
  window.__prism = {receive(m) {
    if (m.type === 'result') {
      const w = waiting.get(m.id); if (!w) return; waiting.delete(m.id);
      m.ok ? w.resolve(m.result) : w.reject(new Error(m.error));
    } else if (m.type === 'topic') {
      for (const fn of subs.get(m.topic) || []) { try { fn(m.data); } catch (e) { console.error(e); } }
    }
  }};
  window.prism = {
    /** 엔진 명령을 부른다. 결과는 Promise */
    call(name, args) { const id = ++seq; post({type: 'call', id, name, args: args || {}}); return new Promise((resolve, reject) => waiting.set(id, {resolve, reject})); },
    /** 토픽을 구독한다(예: "frame"). 끊는 함수를 돌려준다 */
    on(topic, fn) {
      if (!subs.has(topic)) { subs.set(topic, new Set()); post({type: 'subscribe', topic}); }
      subs.get(topic).add(fn);
      return () => { const s = subs.get(topic); s.delete(fn); if (!s.size) { subs.delete(topic); post({type: 'unsubscribe', topic}); } };
    },
  };
  // 마우스를 받을 UI 영역을 엔진에 알린다: data-prism-ui가 붙은 요소와 단추·입력 칸. 나머지는 3D 화면이 받는다
  // 글자 칸에 있지 않으면 키는 게임 몫이다. 단추는 누른 뒤 포커스를 놓아 스페이스·엔터가 다시 누르지 않게 한다
  const typing = () => { const e = document.activeElement; return !!e && (e.isContentEditable || /^(INPUT|TEXTAREA|SELECT)$/.test(e.tagName)); };
  const key = (down) => (e) => {
    if (typing() || e.metaKey) return;
    if (!e.repeat) post({type: 'key', code: e.code, down});
    e.preventDefault();
  };
  addEventListener('keydown', key(true));
  addEventListener('keyup', key(false));
  addEventListener('click', () => { if (!typing() && document.activeElement) document.activeElement.blur(); });
  addEventListener('change', (e) => { if (e.target.matches && e.target.matches('select, [type=checkbox], [type=radio]')) e.target.blur(); });
  let timer = 0;
  const report = () => {
    timer = 0;
    const rects = [];
    for (const el of document.querySelectorAll('[data-prism-ui], [data-stick], [data-action], [data-look], button, input, select, textarea, a[href]')) {
      const r = el.getBoundingClientRect();
      if (r.width > 0 && r.height > 0 && getComputedStyle(el).visibility !== 'hidden') rects.push([r.x, r.y, r.width, r.height]);
    }
    post({type: 'hit', rects});
  };
  const schedule = () => { if (!timer) timer = setTimeout(report, 50); };
  addEventListener('DOMContentLoaded', () => {
    new MutationObserver(schedule).observe(document.documentElement, {subtree: true, childList: true, attributes: true});
    addEventListener('resize', schedule);
    report();
  });
  // 화면의 스틱과 단추
  )JS") +
#include "touch.inc"
                                + R"JS(((event) => post({type: 'touch', event}));
})();)JS";
  return js.c_str();
}

}  // namespace prism::app
