// 읽는 명령의 결과 칸 이름(x-result): 실제 결과에 있는 칸이 모두 스키마에 제목과 함께 있는지 본다.
// 결과에 칸을 더하고 스키마를 잊으면 에디터 기능 창에 영어 키가 그대로 보이므로 여기서 잡는다.
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"

using prism::editor::Json;

namespace {

void missing(const Json& value, const Json& schema, const std::string& path, std::vector<std::string>& out) {
  if (value.is_arr()) {
    if (!schema["items"].is_obj()) return;
    for (const Json& v : value.arr()) missing(v, schema["items"], path + "[]", out);
    return;
  }
  const Json& props = schema["properties"];
  if (!value.is_obj() || !props.is_obj()) return;  // 모양이 정해지지 않은 값
  for (const auto& [k, v] : value.obj()) {
    if (props[k].str("title").empty()) out.push_back(path + "." + k);
    else missing(v, props[k], path + "." + k, out);
  }
}

}  // namespace

TEST_CASE("읽는 명령의 결과 칸은 모두 제목이 있다") {
  prism::Kernel kernel;
  kernel.log().set_sink([](const prism::LogRecord&) {});
  prism::editor::Editor ed(kernel);
  // 물건이 하나씩은 있는 씬: 빈 목록이면 그 안쪽 칸을 못 본다
  for (const char* shape : {"box", "light", "camera", "sound", "particle_emitter", "water", "fire", "weather_zone"})
    ed.run("scene.create", Json::parse(std::string("{\"name\":\"") + shape + "\",\"shape\":\"" + shape + "\"}"));
  ed.run("layer.add", Json::parse(R"({"name":"배경"})"));
  const Json box = ed.run("scene.create", Json::parse(R"({"name":"상자","shape":"box"})"));
  const std::string id = std::to_string(int(box["id"].as_num()));
  const Json mat = ed.run("material.create", Json::parse(R"({"name":"빨강"})"));

  auto args_of = [&](const std::string& name) -> std::string {
    if (name == "audio.clip.check") return R"({"clip":"tone:440"})";
    if (name == "city.building.pick" || name == "city.snap") return R"({"at":[0,0]})";
    if (name == "help.command") return R"({"name":"scene.create"})";
    if (name == "inspector.check") return R"({"component":"mesh","key":"없는 칸","value":1})";
    if (name == "material.get") return "{\"id\":\"" + mat.str("id") + "\"}";
    if (name == "material.slots" || name == "mesh.info" || name == "mesh.edit.elements" || name == "scene.node") return "{\"id\":" + id + "}";
    if (name == "measure.distance") return R"({"from":[0,0,0],"to":[1,2,3]})";
    if (name == "nav.area" || name == "terrain.height" || name == "water.height") return R"({"x":0,"z":0})";
    if (name == "palette.search") return R"({"query":"상자"})";
    if (name == "shader.source") return R"({"name":"mesh"})";
    if (name == "wind.sample") return R"({"position":[0,1,0]})";
    if (name == "file.status") return R"({"cells":true})";
    return "{}";
  };
  size_t seen = 0;
  for (const bool playing : {false, true}) {
    if (playing) ed.run("play.start", Json::object());
    const Json list = ed.run("kernel.commands", Json::object());
    CHECK(list.is_arr());
    if (!list.is_arr()) return;
    for (const Json& c : list.arr()) {
      const Json& s = c["schema"];
      const std::string name = c.str("name");
      if (!s.flag("x-readonly", false)) continue;
      if (!s["x-result"].is_obj()) {
        std::fprintf(stderr, "  x-result 없음: %s\n", name.c_str());
        CHECK(s["x-result"].is_obj());
        continue;
      }
      char* text = prism_command_call(name.c_str(), args_of(name).c_str());
      const Json r = Json::parse(text ? text : "{}");
      prism_string_free(text);
      if (!r.flag("ok", false)) continue;  // 고른 것·그리개가 있어야 하는 명령
      ++seen;
      std::vector<std::string> bad;
      missing(r["result"], s["x-result"], name, bad);
      for (const std::string& b : bad) std::fprintf(stderr, "  제목 없는 칸: %s\n", b.c_str());
      CHECK(bad.empty());
    }
  }
  CHECK(seen > 120);  // 두 번 도니 명령 60개 넘게 실제로 불렀다
}
