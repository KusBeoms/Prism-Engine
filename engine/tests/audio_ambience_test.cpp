// 소리 개편 4단계: 비·바람·천둥 바탕 소리. 기본은 조용하고, 비는 열린 하늘에서 크고 밝으며 지붕 밑에서는 작고 둔하다.
// 바람은 셀수록 크다. 날씨 고리(set_weather_sound)를 따르고, 끄면 손으로 준 값을 쓴다. 설정은 되돌려진다.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/audio.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace audio = prism::editor::audio;

namespace {

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() {
    run("city.new", R"({"from":"empty","size":200})");
    ed.view_eye = {0, 1.6, 0};
    ed.view_right = {1, 0, 0};
    ed.view_forward = {0, 0, -1};
  }
  Json run(const char* name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) std::fprintf(stderr, "  %s: %s\n", name, error.c_str());
    return r;
  }
  // 전체 에너지와 높은 소리 몫 (이웃 표본 차이의 에너지 / 전체)
  struct E {
    double all = 0, high = 0;
    bool finite = true;
  };
  E render(double seconds, int rate = 48000) {
    ed.audio_tick();
    std::vector<float> buf(4800 * 2);
    E e;
    float prev = 0;
    for (int done = 0; done < int(seconds * rate); done += 4800) {
      ed.audio().mix(buf.data(), 4800, rate);
      for (size_t i = 0; i < 4800; ++i) {
        const float x = buf[2 * i];
        if (!std::isfinite(x) || !std::isfinite(buf[2 * i + 1])) e.finite = false;
        e.all += double(x) * x + double(buf[2 * i + 1]) * buf[2 * i + 1];
        e.high += double(x - prev) * (x - prev);
        prev = x;
      }
    }
    return e;
  }
};

}  // namespace

TEST_CASE("audio ambience: 기본은 조용하고, 비는 열린 하늘에서 크고 밝고 지붕 밑에서는 작고 둔하다") {
  Fx f;
  CHECK(f.render(0.5).all == 0);
  const Json info = f.run("audio.ambience.info");
  CHECK(info.str("source", "") == "manual");
  CHECK(info.num("sky", 0) > 0.99);

  f.run("audio.ambience.set", R"({"rain":1})");
  f.render(0.5);  // 값이 따라가는 동안
  const Fx::E open = f.render(1.0);
  CHECK(open.finite);
  CHECK(open.all > 1.0);

  Fx roofed;
  roofed.run("scene.create", R"({"name":"지붕","shape":"box","position":[0,4,0],"components":{"mesh":{"size":[60,0.4,60]},"body":{"type":"static","sound_material":"concrete"}}})");
  roofed.run("audio.ambience.set", R"({"rain":1})");
  const Json ri = roofed.run("audio.ambience.info");
  CHECK(ri.num("sky", 1) < 0.05);
  CHECK(ri["roof"].arr()[2].as_num() < ri["roof"].arr()[0].as_num());  // 콘크리트는 높은 소리를 더 막는다
  roofed.render(0.5);
  const Fx::E under = roofed.render(1.0);
  CHECK(under.finite);
  CHECK(under.all > 1e-3);           // 지붕을 두드리는 소리는 들린다
  CHECK(under.all < open.all * 0.5);  // 그래도 작다
  CHECK(under.high / under.all < open.high / open.all * 0.5);  // 그리고 둔하다
  std::fprintf(stderr, "  비 에너지: 열린 하늘 %.2f (높은 몫 %.3f), 지붕 밑 %.3f (높은 몫 %.4f)\n", open.all, open.high / open.all, under.all,
               under.high / under.all);
}

TEST_CASE("audio ambience: 바람은 셀수록 크고, 천둥은 낮은 우르릉이다") {
  Fx f;
  f.run("audio.ambience.set", R"({"wind":5,"gust":0})");
  f.render(0.5);
  const Fx::E calm = f.render(1.0);
  f.run("audio.ambience.set", R"({"wind":20})");
  f.render(0.5);
  const Fx::E storm = f.render(1.0);
  CHECK(calm.finite && storm.finite);
  CHECK(calm.all > 1e-3);
  CHECK(storm.all > calm.all * 4);

  Fx t;
  t.run("audio.ambience.set", R"({"thunder":60})");
  const Fx::E th = t.render(12.0);
  CHECK(th.finite);
  CHECK(th.all > 1.0);
  CHECK(th.high / th.all < 0.05);  // 거의 낮은 소리
}

TEST_CASE("audio ambience: 날씨를 따르다가 끄면 손으로 준 값, 설정은 되돌려진다") {
  Fx f;
  audio::WeatherSound w;
  w.rain = 0.8f;
  w.wind = 12;
  w.thunder = 2;
  f.ed.set_weather_sound(w);
  Json i = f.run("audio.ambience.info");
  CHECK(i.str("source", "") == "weather");
  CHECK(std::abs(i.num("rain", 0) - 0.8) < 1e-6);
  CHECK(std::abs(i.num("wind", 0) - 12) < 1e-6);

  f.run("audio.ambience.set", R"({"follow_weather":false,"rain":0.25})");
  i = f.run("audio.ambience.info");
  CHECK(i.str("source", "") == "manual");
  CHECK(std::abs(i.num("rain", 0) - 0.25) < 1e-6);
  CHECK(i.num("wind", 1) == 0);

  f.run("edit.undo");
  i = f.run("audio.ambience.info");
  CHECK(i.str("source", "") == "weather");
  CHECK(i["settings"].flag("follow_weather", false));

  f.ed.clear_weather_sound();
  CHECK(f.run("audio.ambience.info").str("source", "") == "manual");
}
