// 연결 플러그인: 서버 주소 규칙, 중계 서버와의 약속, 느린 연결 흉내
#include <string>

#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "prism/net_abi.h"
#include "check.hpp"

using prism::editor::Json;

namespace {

struct Rig {
  prism::Kernel kernel;
  prism::editor::Editor ed{kernel};
  const PrismNetV1* net = nullptr;
  Rig() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    net = static_cast<const PrismNetV1*>(kernel.service(PRISM_NET_SERVICE));
  }
  std::string run(const char* name, const std::string& args, Json* out = nullptr) {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (out) *out = std::move(r);
    return error;
  }
  Json pump(const std::string& in = "[]") {
    Json r;
    run("net.pump", "{\"in\":" + in + "}", &r);
    return r;
  }
  PrismNetMessage next(double now = 0) {
    PrismNetMessage m{};
    net->receive(net->user, now, &m);
    return m;
  }
};

}  // namespace

TEST_CASE("연결: 서버 주소는 wss나 가까운 곳의 ws만") {
  Rig r;
  CHECK(r.net != nullptr);
  for (const char* good : {"wss://play.example.com", "wss://play.example.com:8443/room", "ws://localhost:7777", "ws://127.0.0.1:7777", "ws://192.168.0.12:7777", "ws://[::1]:7777", "ws://my-pc.local:7777", ""})
    CHECK(r.run("net.server.set", std::string("{\"url\":\"") + good + "\"}").empty());
  for (const char* bad : {"http://a.com", "ws://play.example.com", "ws://8.8.8.8", "ws://127.0.0.1.evil.com", "ws://10.evil.com.a.b", "wss://", "wss://a b", "wss://a.com:0", "wss://a.com:99999", "wss://user@a.com", "wss://a.com/?q=1", "wss://a.com; script-src *"})
    CHECK(!r.run("net.server.set", std::string("{\"url\":\"") + bad + "\"}").empty());
  CHECK_EQ(std::string(r.net->server(r.net->user)), std::string());
  CHECK(r.net->open(r.net->user, nullptr, 8) != nullptr);  // 서버가 없으면 열지 않는다
  // 사람만 바꾼다. 되돌리기도 된다
  std::string error;
  r.ed.run("net.server.set", Json::parse(R"({"url":"wss://evil.example"})"), "mcp", &error);
  CHECK(!error.empty());
  r.run("net.server.set", R"({"url":"wss://a.example"})");
  r.run("net.server.set", R"({"url":"wss://b.example"})");
  CHECK_EQ(r.run("edit.undo", "{}"), std::string());
  CHECK_EQ(std::string(r.net->server(r.net->user)), std::string("wss://a.example"));
}

TEST_CASE("연결: 방을 만들고 들어가고 나간다") {
  Rig r;
  r.run("net.server.set", R"({"url":"ws://localhost:7777"})");
  const PrismNetV1& n = *r.net;
  CHECK(n.open(n.user, "../x", 0) != nullptr);
  CHECK(n.open(n.user, nullptr, 4) == nullptr);
  CHECK(n.open(n.user, nullptr, 4) != nullptr);  // 이미 여는 중
  Json p = r.pump();
  CHECK_EQ(p.str("open"), std::string("ws://localhost:7777"));
  CHECK_EQ(p.str("hello"), std::string(R"({"host":4})"));
  CHECK(!r.pump().has("open"));  // 한 번만
  r.pump(R"([["open"],["text","{\"room\":\"K7QM2P\",\"you\":0,\"peers\":[]}"],["text","{\"in\":1}"],["text","1 hello world"],["text","9 stranger"],["text","{\"out\":1}"]])");
  CHECK_EQ(n.phase(n.user), PRISM_NET_HOST);
  PrismNetMessage m = r.next();
  CHECK(m.event == PRISM_NET_READY && m.from == 0 && std::string(m.text) == "K7QM2P");
  m = r.next();
  CHECK(m.event == PRISM_NET_JOIN && m.from == 1);
  m = r.next();
  CHECK(m.event == PRISM_NET_TEXT && m.from == 1 && std::string(m.text, m.size) == "hello world");
  m = r.next();
  CHECK(m.event == PRISM_NET_LEAVE && m.from == 1);
  CHECK_EQ(r.next().event, PRISM_NET_NONE);
  n.send(n.user, -1, "all", 3);
  n.send(n.user, 2, "you", 3);
  p = r.pump();
  CHECK_EQ(p["send"].stringify(), std::string(R"(["* all","2 you"])"));
  r.pump(R"([["close","서버가 꺼짐"]])");
  m = r.next();
  CHECK(m.event == PRISM_NET_END && std::string(m.text) == "서버가 꺼짐");
  CHECK_EQ(n.phase(n.user), PRISM_NET_OFF);

  // 손님: 방장에게만 보내고, 방장이 나가면 끝난다
  CHECK(n.open(n.user, "K7QM2P", 0) == nullptr);
  CHECK_EQ(r.pump().str("hello"), std::string(R"({"join":"K7QM2P"})"));
  r.pump(R"([["open"],["text","{\"room\":\"K7QM2P\",\"you\":2,\"peers\":[0,1]}"]])");
  CHECK_EQ(n.phase(n.user), PRISM_NET_GUEST);
  n.send(n.user, 1, "no", 2);
  n.send(n.user, -1, "no", 2);
  n.send(n.user, 0, "yes", 3);
  CHECK_EQ(r.pump()["send"].stringify(), std::string(R"(["0 yes"])"));
  CHECK(r.pump(R"([["text","{\"out\":0}"]])").flag("close", false));
  while ((m = r.next()).event != PRISM_NET_NONE && m.event != PRISM_NET_END) {}
  CHECK_EQ(m.event, PRISM_NET_END);
}

TEST_CASE("연결: 틀린 글은 버린다") {
  Rig r;
  r.run("net.server.set", R"({"url":"ws://localhost:7777"})");
  const PrismNetV1& n = *r.net;
  n.open(n.user, nullptr, 4);
  r.pump(R"([["open"],["text",""],["text","{"],["text","{\"room\":7}"],["text","[]"],["text","x y"],["text","-1 a"],["text","99999999999999 a"],[],[3],["text"]])");
  CHECK_EQ(n.phase(n.user), PRISM_NET_OPENING);
  r.pump(R"([["text","{\"no\":\"방이 참\"}"]])");
  const PrismNetMessage m = r.next();
  CHECK(m.event == PRISM_NET_END && std::string(m.text) == "방이 참");
}

TEST_CASE("연결: 느린 연결 흉내는 차례를 지킨다") {
  Rig r;
  r.run("net.server.set", R"({"url":"ws://localhost:7777"})");
  const PrismNetV1& n = *r.net;
  n.open(n.user, nullptr, 4);
  r.pump(R"([["open"],["text","{\"room\":\"A\",\"you\":0,\"peers\":[1]}"]])");
  while (r.next().event != PRISM_NET_NONE) {}
  r.run("net.sim.set", R"({"latency":100,"loss":2})");
  // 초마다 60개씩 30초: 순서는 그대로, 적어도 100 ms 늦고, 잃은 것 뒤는 더 늦는다
  int sent = 0, got = 0, slow = 0;
  double worst = 0, least = 1;
  for (int f = 0; f < 60 * 32; ++f) {
    const double now = f / 60.0;
    if (f < 60 * 30) r.pump("[[\"text\",\"1 " + std::to_string(sent++) + "\"]]");
    for (PrismNetMessage m = r.next(now); m.event != PRISM_NET_NONE; m = r.next(now)) {
      CHECK_EQ(std::atoi(m.text), got);
      const double late = now - got / 60.0;
      worst = std::max(worst, late);
      least = std::min(least, late);
      if (late > 0.15) ++slow;
      ++got;
    }
  }
  CHECK_EQ(got, sent);
  CHECK(least >= 0.1 - 1e-6 && least < 0.12);
  CHECK(worst > 0.4 && worst < 1.0);
  CHECK(slow > sent / 50);
}
