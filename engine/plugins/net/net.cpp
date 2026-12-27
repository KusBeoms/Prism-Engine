// net 플러그인: 방을 만들고 들어가고, 글을 주고받는다 (prism/net_abi.h). 상태 맞추기와 예측은 스크립트 실행기의 net이 한다.
//
// 웹소켓은 엔진이 열지 않는다. 브라우저와 웹뷰는 이미 TLS까지 갖춘 웹소켓이 있어서, 앱의 페이지(engine/apps/app/net.js)가 열고
// net.pump 명령으로 프레임마다 한 번 글을 바꾼다. 네이티브와 웹이 같은 길이고 새 의존성이 없다.
//
// 중계 서버(net/relay.mjs)와의 약속. 글 하나가 웹소켓 메시지 하나다:
//   → {"host":8} | {"join":"K7QM2P"}          첫 글
//   ← {"room":"K7QM2P","you":0,"peers":[1,2]} | {"no":"까닭"} | {"in":3} | {"out":3}
//   → "3 글" (3번에게) | "* 글" (모두에게. 방장만)     ← "0 글" (0번이 보냄)
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "prism/city/json.hpp"
#include "prism/net_abi.h"
#include "prism/plugin_abi.h"

namespace {

using prism::city::Json;

constexpr size_t kMaxText = 256 * 1024;       // 글 하나
constexpr size_t kMaxQueue = 8u << 20;        // 밀린 글을 모두 합쳐
constexpr double kRetry = 0.2;                // 흉내: 잃은 글을 TCP가 다시 보내기까지 더 걸리는 시간

struct Event {
  PrismNetEvent kind = PRISM_NET_NONE;
  int from = 0;
  std::string text;
  double at = -1;  // 흉내: 이때부터 준다. 음수면 아직 정하지 않음
};

struct Net {
  const PrismHostApiV1* host = nullptr;
  PrismNetV1 service{};
  std::string server;
  PrismNetPhase phase = PRISM_NET_OFF;
  bool want_open = false, want_close = false, live = false;  // live: 페이지의 웹소켓이 살아 있다
  std::string hello, room, error;
  int me = 0;
  std::vector<int> peers;
  std::deque<Event> in;
  std::vector<std::string> out;
  size_t in_bytes = 0, out_bytes = 0;
  Event last;
  // 느린 연결 흉내 (이 컴퓨터에 들어오는 글에만)
  double latency = 0, jitter = 0, loss = 0, line = 0;
  uint32_t seed = 1;
  // 센 것
  double got = 0, sent = 0, got_bytes = 0, sent_bytes = 0;

  double dice() {
    seed = seed * 1664525u + 1013904223u;
    return double(seed >> 8) / double(1u << 24);
  }
  void push(PrismNetEvent kind, int from, std::string text) {
    in_bytes += text.size();
    in.push_back({kind, from, std::move(text), -1});
  }
  // 방이 끝남
  void end(const std::string& why) {
    if (phase == PRISM_NET_OFF) return;
    phase = PRISM_NET_OFF;
    error = why;
    peers.clear();
    out.clear();
    out_bytes = 0;
    want_open = false;
    want_close = live;
    push(PRISM_NET_END, 0, why);
  }
  void reset() {
    phase = PRISM_NET_OFF;
    peers.clear();
    in.clear();
    out.clear();
    in_bytes = out_bytes = 0;
    want_open = false;
    want_close = live;
    room.clear();
    error.clear();
    line = 0;
  }
  void take(const std::string& text);
};

bool digits(const std::string& s) { return !s.empty() && s.size() <= 5 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); }); }

// 이 컴퓨터나 집 안 주소. 암호화하지 않은 ws://는 여기에만 허용한다
bool near(const std::string& h) {
  if (h == "localhost" || h == "[::1]" || (h.size() > 6 && h.ends_with(".local"))) return true;
  int part[4] = {-1, -1, -1, -1};
  size_t at = 0;
  for (int i = 0; i < 4; ++i) {
    const size_t dot = i < 3 ? h.find('.', at) : h.size();
    if (dot == std::string::npos) return false;
    const std::string p = h.substr(at, dot - at);
    if (!digits(p) || p.size() > 3) return false;
    part[i] = std::atoi(p.c_str());
    if (part[i] > 255) return false;
    at = dot + 1;
  }
  return part[0] == 127 || part[0] == 10 || (part[0] == 192 && part[1] == 168) || (part[0] == 172 && part[1] >= 16 && part[1] <= 31);
}

// wss://이름[:포트][/길] 또는 가까운 곳의 ws://. 비면 연결을 쓰지 않는다. 틀리면 까닭
std::string bad_server(const std::string& url) {
  if (url.empty()) return {};
  if (url.size() > 300) return "주소가 너무 긺";
  const bool safe = url.rfind("wss://", 0) == 0, open = url.rfind("ws://", 0) == 0;
  if (!safe && !open) return "주소는 wss://나 ws://로 시작해야 함";
  const std::string rest = url.substr(safe ? 6 : 5);
  const size_t slash = rest.find('/');
  std::string host = rest.substr(0, slash);
  const std::string path = slash == std::string::npos ? "" : rest.substr(slash);
  for (const unsigned char c : path)
    if (!std::isalnum(c) && !std::strchr("/-_.~", c)) return "주소의 길에는 글자, 숫자, / - _ . ~만";
  if (const size_t colon = host.rfind(':'); colon != std::string::npos && host.back() != ']') {
    const std::string port = host.substr(colon + 1);
    if (!digits(port) || std::atoi(port.c_str()) < 1 || std::atoi(port.c_str()) > 65535) return "포트가 맞지 않음";
    host.resize(colon);
  }
  if (host != "[::1]")
    for (const unsigned char c : host)
      if (!std::isalnum(c) && c != '-' && c != '.') return "서버 이름이 맞지 않음";
  if (host.empty()) return "서버 이름이 없음";
  if (open && !near(host)) return "암호화하지 않은 ws://는 이 컴퓨터나 집 안 주소에만 쓸 수 있음 (밖의 서버는 wss://)";
  return {};
}

void Net::take(const std::string& text) {
  if (phase == PRISM_NET_OFF) return;
  got += 1;
  got_bytes += double(text.size());
  if (text.size() > kMaxText || in_bytes + text.size() > kMaxQueue) return end("받은 글이 너무 큼");
  if (text.empty()) return;
  if (text[0] != '{') {
    const size_t gap = text.find(' ');
    const std::string from = text.substr(0, gap);
    if (gap == std::string::npos || !digits(from)) return;
    const int who = std::atoi(from.c_str());
    if (std::find(peers.begin(), peers.end(), who) == peers.end()) return;
    return push(PRISM_NET_TEXT, who, text.substr(gap + 1));
  }
  if (!Json::valid(text)) return;
  const Json m = Json::parse(text);
  if (m.has("no")) return end(m["no"].is_str() ? m.str("no") : "서버가 거절함");
  if (m["room"].is_str() && phase == PRISM_NET_OPENING) {
    room = m.str("room").substr(0, 16);
    me = int(m.num("you", 0));
    peers.clear();
    if (m["peers"].is_arr())
      for (const Json& p : m["peers"].arr())
        if (p.is_num() && peers.size() < 64) peers.push_back(int(p.as_num()));
    phase = me == 0 ? PRISM_NET_HOST : PRISM_NET_GUEST;
    push(PRISM_NET_READY, me, room);
    for (const int p : peers) push(PRISM_NET_JOIN, p, "");
    return;
  }
  if (phase == PRISM_NET_OPENING) return;
  if (m["in"].is_num() && peers.size() < 64) {
    const int who = int(m["in"].as_num());
    if (who == me || std::find(peers.begin(), peers.end(), who) != peers.end()) return;
    peers.push_back(who);
    push(PRISM_NET_JOIN, who, "");
  } else if (m["out"].is_num()) {
    const int who = int(m["out"].as_num());
    if (!std::erase(peers, who)) return;
    push(PRISM_NET_LEAVE, who, "");
    if (who == 0) end("방장이 나감");
  }
}

// ---------------------------------------------------------------- 서비스

Net& of(void* u) { return *static_cast<Net*>(u); }
const char* sv_server(void* u) { return of(u).server.c_str(); }
int32_t sv_set_server(void* u, const char* url) {
  const std::string s = url ? url : "";
  if (!bad_server(s).empty()) return 0;
  of(u).server = s;
  return 1;
}
const char* sv_open(void* u, const char* room, int32_t players) {
  Net& n = of(u);
  if (n.server.empty()) return "게임 서버가 정해지지 않음 (에디터의 온라인 창에서 정한다)";
  if (n.phase != PRISM_NET_OFF) return "이미 방에 있음";
  if (room) {
    const std::string code = room;
    if (code.empty() || code.size() > 16 || !std::all_of(code.begin(), code.end(), [](unsigned char c) { return std::isalnum(c); })) return "방 번호가 맞지 않음";
  }
  n.reset();
  Json hello = Json::object();
  if (room) hello.set("join", std::string(room));
  else hello.set("host", double(std::clamp(players, 2, 64)));
  n.hello = hello.stringify();
  n.phase = PRISM_NET_OPENING;
  n.want_open = true;
  return nullptr;
}
void sv_close(void* u) { of(u).reset(); }
PrismNetPhase sv_phase(void* u) { return of(u).phase; }
void sv_send(void* u, int32_t to, const char* text, uint32_t size) {
  Net& n = of(u);
  if (n.phase != PRISM_NET_HOST && n.phase != PRISM_NET_GUEST) return;
  if (n.phase == PRISM_NET_GUEST && to != 0) return;
  if (size > kMaxText) return;
  if (n.out_bytes + size > kMaxQueue) return n.end("보낼 글이 너무 많이 밀림");
  std::string s = to < 0 ? "* " : std::to_string(to) + " ";
  s.append(text, size);
  n.sent += 1;
  n.sent_bytes += double(s.size());
  n.out_bytes += s.size();
  n.out.push_back(std::move(s));
}
void sv_receive(void* u, double now, PrismNetMessage* out) {
  Net& n = of(u);
  *out = {PRISM_NET_NONE, 0, "", 0};
  for (Event& e : n.in) {
    if (e.at >= 0) continue;
    double t = now + n.latency + n.jitter * n.dice();
    if (n.loss > 0 && n.dice() < n.loss) t += kRetry + n.latency * 2;  // 잃으면 다시 온다
    e.at = n.line = std::max(n.line, t);                               // 뒤의 글은 앞의 글을 앞지르지 못한다 (TCP)
  }
  if (n.in.empty() || n.in.front().at > now + 1e-9) return;
  n.last = std::move(n.in.front());
  n.in.pop_front();
  n.in_bytes -= std::min(n.in_bytes, n.last.text.size());
  if (n.in.empty() && n.latency + n.jitter + n.loss <= 0) n.line = 0;
  *out = {n.last.kind, n.last.from, n.last.text.c_str(), uint32_t(n.last.text.size())};
}

// ---------------------------------------------------------------- 명령

#define COMMAND(name)                                                          \
  int32_t name(void* user, const char* args, PrismCommandCtx* ctx) {           \
    Net& n = *static_cast<Net*>(user);                                         \
    const std::string body = args && *args ? args : "{}";                      \
    if (!Json::valid(body) || !Json::parse(body).is_obj()) return fail(n, ctx, "인자는 JSON 객체여야 함"); \
    const Json a = Json::parse(body);
int32_t fail(Net& n, PrismCommandCtx* ctx, const std::string& why) {
  n.host->command_error(ctx, why.c_str());
  return 1;
}
int32_t done(Net& n, PrismCommandCtx* ctx, const Json& r) {
  n.host->command_result(ctx, r.stringify().c_str());
  return 0;
}
Json server_json(const Net& n) {
  Json r = Json::object();
  r.set("url", n.server);
  return r;
}
COMMAND(server_get)
  (void)a;
  return done(n, ctx, server_json(n));
}
COMMAND(server_set)
  const std::string url = a.str("url");
  if (const std::string why = bad_server(url); !why.empty()) return fail(n, ctx, why);
  if (n.phase != PRISM_NET_OFF && url != n.server) return fail(n, ctx, "방에 있는 동안에는 서버를 바꿀 수 없음");
  n.server = url;
  const char changed = 1;
  n.host->publish(n.host->host, n.host->topic_id(n.host->host, "net.server"), &changed, 1);  // 스크립트 플러그인이 프로젝트에 저장한다
  return done(n, ctx, server_json(n));
}
Json sim_json(const Net& n) {
  Json r = Json::object();
  r.set("latency", n.latency * 1000);
  r.set("jitter", n.jitter * 1000);
  r.set("loss", n.loss * 100);
  return r;
}
COMMAND(sim_set)
  if (a["latency"].is_num()) n.latency = std::clamp(a["latency"].as_num(), 0.0, 2000.0) / 1000;
  if (a["jitter"].is_num()) n.jitter = std::clamp(a["jitter"].as_num(), 0.0, 2000.0) / 1000;
  if (a["loss"].is_num()) n.loss = std::clamp(a["loss"].as_num(), 0.0, 50.0) / 100;
  return done(n, ctx, sim_json(n));
}
COMMAND(info)
  (void)a;
  static const char* const names[] = {"off", "opening", "host", "guest"};
  Json r = Json::object();
  r.set("url", n.server);
  r.set("phase", names[n.phase]);
  r.set("room", n.room);
  r.set("me", n.me);
  Json peers = Json::array();
  for (const int p : n.peers) peers.push(p);
  r.set("peers", std::move(peers));
  r.set("error", n.error);
  r.set("sent", n.sent);
  r.set("received", n.got);
  r.set("sent_bytes", n.sent_bytes);
  r.set("received_bytes", n.got_bytes);
  r.set("sim", sim_json(n));
  return done(n, ctx, r);
}
// 페이지의 웹소켓과 글을 바꾼다. in: [["open"], ["text", 글], ["close", 까닭]]
COMMAND(pump)
  if (a["in"].is_arr())
    for (const Json& e : a["in"].arr()) {
      if (!e.is_arr() || e.size() == 0 || !e[size_t(0)].is_str()) continue;
      const std::string& kind = e[size_t(0)].as_str();
      const std::string text = e.size() > 1 && e[size_t(1)].is_str() ? e[size_t(1)].as_str() : "";
      if (kind == "open") n.live = true;
      else if (kind == "text") n.take(text);
      else if (kind == "close") {
        n.live = false;
        n.end(text.empty() ? "연결이 끊김" : text);
        n.want_close = false;
      }
    }
  Json r = Json::object();
  if (n.want_close) r.set("close", true);
  if (n.want_open) {
    r.set("open", n.server);
    r.set("hello", n.hello);
  }
  n.want_open = n.want_close = false;
  Json out = Json::array();
  for (std::string& s : n.out) out.push(std::move(s));
  n.out.clear();
  n.out_bytes = 0;
  r.set("send", std::move(out));
  r.set("on", n.phase != PRISM_NET_OFF);
  return done(n, ctx, r);
}
#undef COMMAND

int32_t reg(const PrismHostApiV1* host, void** out) {
  auto* n = new Net;
  n->host = host;
  const std::string url = R"J("url":{"type":"string","maxLength":300,"default":"","title":"서버 주소","description":"wss://이름[:포트][/길]. 이 컴퓨터나 집 안이면 ws://도 된다. 비면 온라인을 쓰지 않는다"})J";
  const std::string sim =
      R"J("latency":{"type":"number","minimum":0,"maximum":2000,"title":"늦음 (ms)"},"jitter":{"type":"number","minimum":0,"maximum":2000,"title":"들쭉날쭉 (ms)"},"loss":{"type":"number","minimum":0,"maximum":50,"title":"잃음 (%)"})J";
  const auto obj = [](const char* title, const std::string& flags, const std::string& props, const std::string& result) {
    return std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"net",)J" + flags + R"J("additionalProperties":false,"properties":{)J" + props +
           R"J(},"x-result":{"type":"object","properties":{)J" + result + "}}}";
  };
  const std::string s_get = obj("게임 서버", R"J("x-readonly":true,)J", "", url);
  // 어디로 연결할지는 사람만 정한다: 스크립트와 AI는 못 바꾼다
  const std::string s_set = obj("게임 서버 정하기", R"J("x-undo":{"read":"net.server.get","write":"net.server.set"},"x-human-only":true,"x-panel":"온라인",)J", url, url);
  const std::string s_sim = obj("느린 연결 흉내", R"J("x-history":false,"x-panel":"온라인",)J", sim, sim);
  const std::string s_info =
      obj("연결 상태", R"J("x-readonly":true,)J", "",
          url + R"J(,"phase":{"type":"string","enum":["off","opening","host","guest"],"title":"상태"},"room":{"type":"string","title":"방 번호"},"me":{"type":"integer","title":"내 번호 (방장 0)"},"peers":{"type":"array","items":{"type":"integer"},"title":"다른 사람"},"error":{"type":"string","title":"끊긴 까닭"},"sent":{"type":"integer","title":"보낸 글"},"received":{"type":"integer","title":"받은 글"},"sent_bytes":{"type":"integer","title":"보낸 바이트"},"received_bytes":{"type":"integer","title":"받은 바이트"},"sim":{"type":"object","title":"흉내","properties":{)J" +
              sim + "}}");
  const std::string s_pump = obj("글 바꾸기", R"J("x-history":false,"x-human-only":true,"x-ui":"none","x-ui-why":"앱의 페이지가 프레임마다 부른다",)J",
                                 R"J("in":{"type":"array","maxItems":10000,"items":{"type":"array","items":{"type":"string"}},"title":"들어온 일"})J",
                                 R"J("open":{"type":"string","title":"열 주소"},"hello":{"type":"string","title":"첫 글"},"close":{"type":"boolean","title":"닫기"},"send":{"type":"array","items":{"type":"string"},"title":"보낼 글"},"on":{"type":"boolean","title":"연결을 쓰는 중"})J");
  const PrismCommandDesc cmds[] = {
      {"net.server.get", "이 프로젝트의 게임 서버(중계) 주소", s_get.c_str(), server_get, n},
      {"net.server.set", "게임 서버(중계) 주소를 정한다. 게임은 이 서버에만 연결한다. 사람만 할 수 있다", s_set.c_str(), server_set, n},
      {"net.sim.set", "느린 연결을 흉내 낸다: 이 컴퓨터에 들어오는 글을 늦춘다. 잃은 글은 웹소켓처럼 다시 와서 뒤의 글까지 늦어진다. 저장하지 않는다", s_sim.c_str(), sim_set, n},
      {"net.info", "방과 연결의 모습: 상태, 방 번호, 사람들, 주고받은 양", s_info.c_str(), info, n},
      {"net.pump", "앱의 페이지가 연 웹소켓과 글을 바꾼다", s_pump.c_str(), pump, n},
  };
  for (const auto& c : cmds)
    if (host->register_command(host->host, &c) != 0) {
      delete n;
      return 1;
    }
  if (const char* v = host->state_get(host->host, "server"); v && bad_server(v).empty()) n->server = v;
  n->service = {sizeof(PrismNetV1), n, sv_server, sv_set_server, sv_open, sv_close, sv_phase, sv_send, sv_receive};
  host->service_put(host->host, PRISM_NET_SERVICE, &n->service);
  *out = n;
  return 0;
}

void shutdown(void* state) {
  auto* n = static_cast<Net*>(state);
  n->host->service_put(n->host->host, PRISM_NET_SERVICE, nullptr);
  n->host->state_put(n->host->host, "server", n->server.c_str());
  delete n;
}

const PrismPluginV1 kDesc = {PRISM_PLUGIN_ABI_V1, "prism.net", "0.1.0", 3, nullptr, 0, reg, shutdown};

}  // namespace

extern "C" PRISM_PLUGIN_ENTRY(prism_plugin_net) { return &kDesc; }
