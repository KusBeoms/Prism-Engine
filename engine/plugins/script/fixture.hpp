// 스크립트 플러그인 검사가 같이 쓰는 것: 플러그인을 붙인 에디터 하나와 짧은 도움 함수.
#pragma once

#include <cmath>
#include <cstdio>
#include <string>

#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;

struct Fixture {
  Kernel kernel;
  Editor ed{kernel};
  Fixture() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
  }
  Json run(const char* name, const Json& args, const char* origin = "editor", std::string* error = nullptr) {
    std::string e;
    Json r = ed.run(name, args, origin, &e);
    if (error) *error = e;
    else if (!e.empty()) std::printf("  %s: %s\n", name, e.c_str());
    return r;
  }
  Json run(const char* name, const char* args = "{}", const char* origin = "editor", std::string* error = nullptr) { return run(name, Json::parse(args), origin, error); }
  void file(const char* path, const char* text) {
    Json a = Json::object();
    a.set("path", path);
    a.set("text", text);
    run("script.file.set", a);
  }
  NodeId make(const char* args) { return NodeId(run("scene.create", args).num("id", 0)); }
  void play() { run("play.start", R"({"mode":"game"})"); }
  void frames(int n, double dt = 1.0 / 60) {
    for (int i = 0; i < n; ++i) ed.play_tick(dt);
  }
  Json comp(NodeId id, const char* name) { return ed.scene().get(id)->components[name]; }
  double pos(NodeId id, int k) { return prism::xf::get(prism::editor::node_trs(*ed.scene().get(id)).position, k); }
  std::string errors() {
    const Json r = run("script.status");
    std::string s;
    for (const Json& e : r["errors"].arr()) s += e.str("message") + "\n";
    return s;
  }
  std::string text(const char* key) { return state(key).as_str(); }  // 임시 값을 가리키지 않게 복사
  Json state(const char* key) {
    Json a = Json::object();
    a.set("key", key);
    return run("ui.state.get", a)["value"];
  }
};

inline bool near(double a, double b, double e) { return std::abs(a - b) < e; }
