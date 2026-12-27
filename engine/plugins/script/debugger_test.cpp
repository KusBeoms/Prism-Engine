// 스크립트 디버거: 중단점, 한 줄씩(앞뒤), 부른 차례, 변수. 게임에 영향을 주지 않는다
#include <chrono>
#include <cstdio>
#include <string>

#include "check.hpp"
#include "fixture.hpp"

namespace {

const char* const kMain = R"TS(import {twice} from './lib';
const list = [1, 2, 3];
export default class extends Script {
  hp = 5;
  get secret() { ui.set('touched', true); return 1; }
  update(dt) {
    const speed = twice(this.hp);
    let total = 0;
    for (const n of list) {
      total += n;
    }

    // 문장이 없는 줄
    this.hp += 1;
    ui.set('hp', this.hp);
  }
})TS";
const char* const kLib = R"TS(export function twice(x) {
  const y = x * 2;
  return y;
})TS";

struct Debug : Fixture {
  Debug() {
    file("a.js", kMain);
    file("lib.js", kLib);
    make(R"({"shape":"empty","components":{"script":{"file":"a.js"}}})");
  }
  void at(const char* path, int line, bool on = true) {
    run("script.debug.break", ("{\"path\":\"" + std::string(path) + "\",\"line\":" + std::to_string(line) + ",\"on\":" + (on ? "true" : "false") + "}").c_str());
  }
  using Fixture::state;
  Json state() { return run("script.debug.state"); }
  std::string step(const char* kind = "over") { return where(run("script.debug.step", (std::string(R"({"kind":")") + kind + "\"}").c_str())); }
  static std::string where(const Json& r) { return r["stopped"].is_obj() ? r["stopped"].str("file") + ":" + std::to_string(int(r["stopped"].num("line", 0))) : "-"; }
  std::string value(const char* name) {
    const Json r = state();
    for (const Json& v : r["stopped"]["vars"].arr())
      if (v.str("name") == name) return v.str("value");
    return "(없음)";
  }
  bool paused() { return run("play.state").flag("paused", false); }
};

}  // namespace

TEST_CASE("디버거: 중단점에 멈추고 한 줄씩 앞뒤로 간다") {
  Debug f;
  f.at("a.js", 7);
  f.play();
  f.frames(3);
  CHECK(f.paused());
  CHECK_EQ(Debug::where(f.state()), std::string("a.js:7"));
  CHECK_EQ(f.value("this").substr(0, 1) != "(", true);
  CHECK(f.value("this").find("hp: 5") != std::string::npos);
  CHECK_EQ(f.value("list"), std::string("(3) [1, 2, 3]"));
  CHECK(f.value("dt").rfind("0.0166", 0) == 0);
  CHECK_EQ(f.value("speed"), std::string("(없음)"));  // 아직 정해지지 않음
  CHECK_EQ(f.step("into"), std::string("lib.js:2"));
  CHECK_EQ(f.value("x"), std::string("5"));
  const Json now = f.state(), stack = now["stopped"]["stack"];
  CHECK_EQ(stack.size(), size_t(2));
  CHECK_EQ(stack[0].str("name"), std::string("twice"));
  CHECK_EQ(stack[1].str("name"), std::string("update"));
  CHECK_EQ(stack[1].num("line", 0), 7.0);
  CHECK_EQ(f.step("into"), std::string("lib.js:3"));
  CHECK_EQ(f.value("y"), std::string("10"));
  CHECK_EQ(f.step("out"), std::string("a.js:8"));
  CHECK_EQ(f.value("speed"), std::string("10"));
  CHECK_EQ(f.step("back"), std::string("a.js:7"));
  CHECK_EQ(f.step(), std::string("a.js:8"));  // 함수 안은 건너뛴다
  CHECK_EQ(f.step(), std::string("a.js:9"));
  CHECK_EQ(f.step(), std::string("a.js:10"));
  CHECK_EQ(f.step(), std::string("a.js:10"));
  CHECK_EQ(f.value("n"), std::string("2"));
  CHECK_EQ(f.value("total"), std::string("1"));
  CHECK_EQ(f.step(), std::string("a.js:10"));
  CHECK_EQ(f.step(), std::string("a.js:14"));
  CHECK_EQ(f.step(), std::string("a.js:15"));
  CHECK_EQ(f.step(), std::string("a.js:7"));  // 프레임 끝을 넘으면 다음 프레임
  CHECK(f.value("this").find("hp: 6") != std::string::npos);
  CHECK(f.paused());
  CHECK(f.state("touched").is_null());  // getter를 부르지 않는다
  CHECK_EQ(f.errors(), std::string());
}

TEST_CASE("디버거: 이어 가기, 빼기, 문장 없는 줄, 중단점 없이 시작한 게임") {
  Debug f;
  f.at("a.js", 12);  // 빈 줄: 다음 문장(14)에 걸린다
  f.play();
  f.frames(1);
  CHECK_EQ(Debug::where(f.state()), std::string("a.js:14"));
  CHECK_EQ(f.state()["breakpoints"][0].num("at", 0), 14.0);
  CHECK_EQ(f.step("continue"), std::string("-"));
  CHECK(!f.paused());
  f.frames(1);
  CHECK_EQ(Debug::where(f.state()), std::string("a.js:14"));
  CHECK_EQ(f.state("hp").as_num(), 7.0);  // 멈춘 프레임까지 두 번
  // 멈춘 채 play.pause로 그냥 돌려도 다음 프레임에 다시 걸린다
  f.run("play.pause", R"({"on":false})");
  f.frames(1);
  CHECK_EQ(f.state("hp").as_num(), 8.0);
  f.at("a.js", 12, false);
  f.step("continue");
  f.frames(10);
  CHECK_EQ(f.state("hp").as_num(), 18.0);
  CHECK(!f.paused());
  f.at("lib.js", 3);  // 도는 중에 더해도 바로 걸린다
  f.frames(1);
  CHECK_EQ(Debug::where(f.state()), std::string("lib.js:3"));
  f.run("play.stop", R"({"keep":"none"})");
  CHECK(!f.state().flag("armed", true));
  f.run("script.debug.clear");
  f.play();
  f.frames(2);
  f.at("a.js", 7);
  CHECK(!f.state().flag("armed", true));
  std::string error;
  f.run("script.debug.step", "{}", "editor", &error);
  CHECK(error.find("다시 시작") != std::string::npos);
  f.frames(3);
  CHECK(!f.paused());
  error.clear();
  f.run("script.debug.break", R"({"path":"none.js","line":1})", "editor", &error);
  CHECK(!error.empty());
}

TEST_CASE("디버거: 스크립트에서는 부를 수 없고, 많이 도는 줄은 자르고, 시간 한도에 걸리지 않는다") {
  Fixture f;
  f.file("b.js", R"TS(export default class extends Script {
  update() {
    let sum = 0;
    for (let i = 0; i < 20000; ++i) {
      sum += i;
    }
    ui.set('sum', sum);
    try { engine('script.debug.clear'); } catch (e) { ui.set('why', String(e.message)); }
  }
})TS");
  f.make(R"({"shape":"empty","components":{"script":{"file":"b.js"}}})");
  f.run("script.debug.break", R"({"path":"b.js","line":3})");
  f.play();
  const auto t0 = std::chrono::steady_clock::now();
  f.frames(1);
  std::printf("줄 2만 번을 도는 프레임을 적는 시간 %.0f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  const Json s = f.run("script.debug.state")["stopped"];
  CHECK(s.flag("cut", false));
  CHECK_EQ(s.num("steps", 0), 5000.0);
  CHECK_EQ(f.state("sum").as_num(), 199990000.0);
  CHECK(!f.text("why").empty());
  CHECK_EQ(f.errors(), std::string());
}
