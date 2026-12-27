// 빌드한 앱의 페이지 ↔ 엔진 다리(UiBridge) 검사. 운영체제 웹뷰 없이 메시지 규칙만 본다.
#include <string>

#include "check.hpp"
#include "ui_bridge.hpp"

using prism::app::UiBridge;

TEST_CASE("앱 다리: 명령 호출 결과를 같은 id로 돌려준다") {
  std::string got_name, got_args;
  UiBridge b([&](const std::string& n, const std::string& a) {
    got_name = n;
    got_args = a;
    return std::string("{\"ok\":true,\"result\":{\"x\":1}}");
  });
  const std::string js = b.on_message(R"({"type":"call","id":7,"name":"viewer.stats","args":{"a":2}})");
  CHECK_EQ(got_name, std::string("viewer.stats"));
  CHECK_EQ(got_args, std::string("{\"a\":2}"));
  CHECK(js.find("window.__prism.receive({\"type\":\"result\",\"id\":7,\"ok\":true,\"result\":{\"x\":1}})") !=
        std::string::npos);
  CHECK_EQ(b.messages(), size_t(1));
  CHECK_EQ(b.calls(), size_t(1));
  // 이름이 없으면 엔진을 부르지 않고 실패를 돌려준다
  got_name.clear();
  CHECK(b.on_message(R"({"type":"call","id":8})").find("\"ok\":false") != std::string::npos);
  CHECK(got_name.empty());
  // JSON이 아니면 무시
  CHECK(b.on_message("not json").empty());
}

TEST_CASE("앱 다리: 프레임 토픽은 구독·간격·변화가 있을 때만") {
  UiBridge b([](const std::string&, const std::string&) { return std::string("{\"ok\":true,\"result\":null}"); });
  CHECK(b.frame_topic(1.0, {1, 16.0, 800, 600}).empty());  // 구독 전
  b.on_message(R"({"type":"subscribe","topic":"frame"})");
  CHECK(b.subscribed("frame"));
  const std::string first = b.frame_topic(1.0, {1, 16.0, 800, 600});
  CHECK(first.find("\"topic\":\"frame\"") != std::string::npos);
  CHECK(first.find("\"fps\":62.5") != std::string::npos);
  CHECK(b.frame_topic(1.1, {2, 16.0, 800, 600}).empty());   // 간격(0.25초) 전
  CHECK(!b.frame_topic(1.3, {3, 16.0, 800, 600}).empty());  // 프레임 번호가 바뀜
  CHECK(b.frame_topic(1.6, {3, 16.0, 800, 600}).empty());   // 같은 값은 다시 보내지 않는다
  b.on_message(R"({"type":"unsubscribe","topic":"frame"})");
  CHECK(b.frame_topic(5.0, {9, 16.0, 800, 600}).empty());
}

TEST_CASE("앱 다리: 화면의 스틱과 단추를 동작으로 넘긴다") {
  UiBridge b([](const std::string&, const std::string&) { return std::string(); });
  std::string got;
  double look = 0;
  b.on_action = [&](const std::string& a, double v, int p) { got += a + ":" + std::to_string(int(v * 10)) + ":" + std::to_string(p) + " "; };
  b.on_look = [&](double dx, double dy) { look += dx * 100 + dy; };
  b.on_message(R"({"type":"touch","event":["action","forward",0.5,2]})");
  b.on_message(R"({"type":"touch","event":["action","jump",1]})");
  b.on_message(R"({"type":"touch","event":["move",3,-2]})");
  b.on_message(R"({"type":"touch","event":["action"]})");
  b.on_message(R"({"type":"touch","event":[1,2,3]})");
  CHECK_EQ(got, std::string("forward:5:2 jump:10:1 "));
  CHECK_EQ(look, 298.0);
  const std::string js = UiBridge::bootstrap_js();
  CHECK(js.find("data-stick") != std::string::npos);
  CHECK(js.find("type: 'touch'") != std::string::npos);
}

TEST_CASE("앱 다리: UI 영역 밖은 3D 화면 몫") {
  UiBridge b([](const std::string&, const std::string&) { return std::string(); });
  CHECK(!b.hit(10, 10));  // 영역을 받기 전
  b.on_message(R"({"type":"hit","rects":[[0,0,100,50],[200,200,10,10],[1,2]]})");
  CHECK(b.hit(10, 10));
  CHECK(b.hit(205, 205));
  CHECK(!b.hit(100, 10));  // 오른쪽 끝은 밖
  CHECK(!b.hit(150, 150));
  b.on_message(R"({"type":"hit","rects":[]})");
  CHECK(!b.hit(10, 10));
}

TEST_CASE("앱 다리: 페이지로 보내는 글에서 U+2028을 바꾼다") {
  const std::string js = prism::app::to_page("{\"s\":\"a\xE2\x80\xA8" "b\"}");
  CHECK(js.find("\\u2028") != std::string::npos);
  CHECK(js.find("\xE2\x80\xA8") == std::string::npos);
  CHECK(!UiBridge::bootstrap_js() || std::string(UiBridge::bootstrap_js()).find("window.prism") != std::string::npos);
}

TEST_CASE("앱 다리: 게임 상태 값은 구독하면 전부, 그다음은 바뀐 것만 프레임마다 한 번") {
  UiBridge b([](const std::string&, const std::string&) { return std::string(); });
  b.on_state(R"({"key":"score","value":10})");
  b.on_state(R"({"key":"name","value":"하나"})");
  CHECK(b.state_topic().empty());  // 구독 전
  b.on_message(R"({"type":"subscribe","topic":"state"})");
  const std::string all = b.state_topic();
  CHECK(all.find("\"score\":10") != std::string::npos);
  CHECK(all.find("\"name\":\"하나\"") != std::string::npos);
  CHECK(b.state_topic().empty());  // 바뀐 것 없음
  b.on_state(R"({"key":"score","value":11})");
  b.on_state(R"({"key":"score","value":12})");  // 한 프레임에 두 번 → 마지막 값 하나
  const std::string one = b.state_topic();
  CHECK(one.find("\"score\":12") != std::string::npos);
  CHECK(one.find("name") == std::string::npos);
  b.on_state("깨진 글");
  CHECK(b.state_topic().empty());
}

TEST_CASE("앱 다리: 페이지가 넘긴 키는 게임으로, 가둔 마우스는 3D 화면으로") {
  UiBridge b([](const std::string&, const std::string&) { return std::string("{\"ok\":true,\"result\":null}"); });
  std::string got;
  b.on_message(R"({"type":"key","code":"KeyW","down":true})");  // 받을 곳이 없어도 된다
  b.on_key = [&](const std::string& code, bool down) { got += code + (down ? "+" : "-"); };
  b.on_message(R"({"type":"key","code":"KeyW","down":true})");
  b.on_message(R"({"type":"key","code":"KeyW","down":false})");
  CHECK_EQ(got, std::string("KeyW+KeyW-"));
  b.on_message(R"({"type":"hit","rects":[[10,10,20,20]]})");
  CHECK(b.hit(15, 15));
  b.interactive = false;
  CHECK(!b.hit(15, 15));
}
