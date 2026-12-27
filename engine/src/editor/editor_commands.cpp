// 에디터 코어 명령. 이름·스키마·실행 취소 규칙은 에디터 화면과 MCP가 똑같이 쓴다.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "editor_impl.hpp"
#include "prism/editor/colliders.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/post_volumes.hpp"
#include "prism/editor/weather_zones.hpp"
#include "prism/editor/particles.hpp"
#include "prism/editor/water.hpp"
#include "prism/editor/state.hpp"
#include "prism/editor/probe_volumes.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;

Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

int32_t trampoline(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* h = static_cast<Editor::Impl::Handler*>(user);
  const std::string text = args && *args ? args : "{}";
  Json a = Json::valid(text) ? Json::parse(text) : Json::object();
  if (!a.is_obj()) a = Json::object();
  Out o = h->fn(a);
  if (!o.ok) {
    detail::command_error(ctx, o.error.c_str());
    return 1;
  }
  detail::command_result(ctx, o.value.stringify().c_str());
  return 0;
}

Json ids_json(const std::vector<NodeId>& ids) {
  Json a = Json::array();
  for (NodeId id : ids) a.push(double(id));
  return a;
}

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  return s;
}

// 팔레트 찾기 점수: 0이면 안 맞음. 앞부분 일치 > 단어 시작 > 들어 있음 > 글자 순서대로
int match_score(const std::string& text, const std::string& query) {
  if (query.empty()) return 1;
  const std::string t = lower(text), q = lower(query);
  if (t.rfind(q, 0) == 0) return 1000 - int(t.size());
  const size_t at = t.find(q);
  if (at != std::string::npos) {
    const bool word = at > 0 && (t[at - 1] == ' ' || t[at - 1] == '.' || t[at - 1] == '_');
    return (word ? 800 : 600) - int(at);
  }
  // 글자 순서대로 (UTF-8 바이트 단위로도 한글 음절 순서가 지켜진다)
  size_t j = 0;
  for (size_t i = 0; i < t.size() && j < q.size(); ++i)
    if (t[i] == q[j]) ++j;
  return j == q.size() ? 200 - int(t.size()) : 0;
}


// 오른쪽 클릭한 노드들이 명령의 x-when(editor.hpp)에 맞는가.
// 노드 십만 개를 골라도 명령마다 다시 훑지 않게, 자리(self·up·down)마다 컴포넌트를 한 번만 센다.
class ContextNodes {
public:
  ContextNodes(const Scene& scene, const std::vector<NodeId>& ids) : sc_(scene), ids_(ids) {}

  bool fits(const Json& when) {
    if (!when.is_obj()) return true;
    const size_t min = size_t(when.num("min", 1));
    if (when.flag("children", false)) return any([](const Node& n) { return !n.children.empty(); });
    if (when.flag("merged", false))
      return any([](const Node& n) {
        const std::string asset = n.components["mesh"].str("asset");
        const MeshAsset* ma = asset.empty() ? nullptr : mesh_store().resolve(asset);
        return ma && ma->parts.is_arr() && ma->parts.size() > 0;
      });
    if (!when["has"].is_arr()) return sc_.top_level(ids_).size() >= min;
    const std::map<std::string, size_t, std::less<>>& have = counts(when.str("in", "self"));
    for (const Json& name : when["has"].arr())
      if (auto it = have.find(name.as_str()); it != have.end() && it->second >= min) return true;
    return false;
  }

private:
  using Counts = std::map<std::string, size_t, std::less<>>;

  template <class F>
  bool any(F f) const {
    for (NodeId id : ids_)
      if (const Node* n = sc_.get(id); n && f(*n)) return true;
    return false;
  }

  const Counts& counts(const std::string& where) {
    if (auto it = made_.find(where); it != made_.end()) return it->second;
    Counts& c = made_[where];
    std::set<NodeId> seen;
    auto add = [&](NodeId id) {
      const Node* n = seen.insert(id).second ? sc_.get(id) : nullptr;
      if (!n) return false;
      for (auto& [name, v] : n->components.obj())
        if (v.is_obj()) ++c[name];
      return true;
    };
    if (where == "down") {
      for (NodeId top : sc_.top_level(ids_))
        for (NodeId id : sc_.subtree(top)) add(id);
    } else {
      for (NodeId id : ids_)
        for (NodeId at = id; at && add(at) && where == "up";) at = sc_.get(at)->parent;
    }
    return c;
  }

  const Scene& sc_;
  const std::vector<NodeId>& ids_;
  std::map<std::string, Counts> made_;
};

}  // namespace

std::vector<NodeId> Editor::Impl::ids_or_selection(const Json& a, const char* key) const {
  std::vector<NodeId> out;
  Scene& sc = ed.scene();
  if (const Json& ids = a[key]; ids.is_arr()) {
    for (auto& x : ids.arr())
      if (x.is_num() && sc.has(NodeId(x.as_num()))) out.push_back(NodeId(x.as_num()));
    return out;
  }
  for (NodeId id : ed.selection_)
    if (sc.has(id)) out.push_back(id);
  return out;
}

void Editor::Impl::def(const char* name, const char* description, const char* schema, Fn fn, const char* plugin) {
  auto h = std::make_unique<Handler>(Handler{&ed, std::move(fn)});
  const std::string full = with_result_schema(name, schema);
  PrismCommandDesc d{name, description, full.c_str(), trampoline, h.get()};
  if (ed.kernel_.commands().add(d, plugin) == 0) handlers.push_back(std::move(h));
}

void Editor::Impl::replace_scene(const std::string& name, const Json& j) {
  auto& scenes = ed.scenes_;
  auto& order = ed.scene_order_;
  if (j.is_null()) {
    scenes.erase(name);
    std::erase(order, name);
    if (ed.active_ == name) {
      if (order.empty()) {
        auto s = std::make_unique<Scene>("씬 1");
        s->set_recorder(&recorder);
        order.push_back(s->name());
        scenes.emplace(s->name(), std::move(s));
      }
      ed.active_ = order.front();
      ed.set_selection({});
    }
    return;
  }
  auto s = std::make_unique<Scene>(Scene::from_json(j));
  if (const int n = s->relink())  // 0.3.1까지는 플레이를 멈춘 뒤 끊긴 씬이 저장될 수 있었다
    ed.notify("warn", "씬 '" + name + "'의 끊긴 노드 연결 " + std::to_string(n) + "곳을 고쳐 열었음", "file.open");
  s->set_recorder(&recorder);
  if (!scenes.count(name)) order.push_back(name);
  scenes[name] = std::move(s);
}

bool Editor::Impl::create_scene(const std::string& name) {
  if (ed.scenes_.count(name)) return false;
  if (ed.txn_) {
    SceneDelta& d = delta_for(name);
    if (!d.whole) {
      d.whole = true;
      d.whole_before = nullptr;
    }
  }
  auto s = std::make_unique<Scene>(name);
  s->set_recorder(&recorder);
  ed.scene_order_.push_back(name);
  ed.scenes_.emplace(name, std::move(s));
  return true;
}

bool Editor::Impl::remove_scene(const std::string& name) {
  Scene* s = ed.scene(name);
  if (!s) return false;
  if (ed.txn_) {
    SceneDelta& d = delta_for(name);
    if (!d.whole) {
      d.whole = true;
      d.whole_before = s->to_json();
    }
  }
  replace_scene(name, nullptr);
  return true;
}

void Editor::Impl::register_builtin_components() {
  auto add = [&](const char* name, const char* title, const char* description, const char* schema) {
    ed.add_component_type({name, title, description, Json::parse(schema), "prism.editor"});
  };
  add("transform", "변형", "위치(m), 회전(도, XYZ 순서), 크기", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"위치","x-unit":"length"},
      "rotation":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"회전(도)"},
      "scale":{"type":"array","items":{"type":"number","exclusiveMinimum":0},"minItems":3,"maxItems":3,"default":[1,1,1],"title":"크기"}
    }})J");
  add("mesh", "메시", "기본 도형과 색", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "shape":{"type":"string","enum":["box","sphere","plane","cylinder","cone","stairs","ramp"],"default":"box","title":"도형"},
      "asset":{"type":"string","maxLength":64,"default":"","title":"메시 에셋","x-asset":"mesh"},
      "size":{"type":"array","items":{"type":"number","exclusiveMinimum":0},"minItems":3,"maxItems":3,"default":[1,1,1],"title":"크기(m)","x-unit":"length"},
      "color":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"default":[0.8,0.8,0.8],"title":"색","x-widget":"color"},
      "offset":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"모양 위치(피벗 기준, m)","x-unit":"length"},
      "roughness":{"type":"number","minimum":0,"maximum":1,"default":0.5,"title":"거칠기"},
      "metallic":{"type":"number","minimum":0,"maximum":1,"default":0,"title":"금속도"},
      "emissive":{"type":"array","items":{"type":"number","minimum":0,"maximum":100},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"스스로 내는 빛","x-widget":"color"},
      "materials":{"type":"array","items":{"type":"string","maxLength":64},"maxItems":256,"default":[],"title":"슬롯 재질","x-asset":"material"},
      "cast_shadow":{"type":"boolean","default":true,"title":"그림자 드리우기"},
      "mirror":{"type":"boolean","default":false,"title":"거울 (매끈한 금속으로 비춘다. 판이면 평면 반사)"},
      "mirror_reflectance":{"type":"number","minimum":0,"maximum":1,"default":0.9,"title":"거울 반사율 (비칠 때마다 남는 빛)"},
      "mirror_tint":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"default":[0.92,0.97,0.93],"title":"거울 색 (겹겹이 비칠수록 짙어진다)","x-widget":"color"},
      "mirror_roughness":{"type":"number","minimum":0,"maximum":0.2,"default":0.02,"title":"거울 거칠기"},
      "wind_sway":{"type":"number","minimum":0,"maximum":1,"default":0,"title":"바람에 흔들림 (나무·풀, 위쪽일수록 많이)"},
      "wind_branches":{"type":"number","minimum":0,"maximum":1,"default":0.5,"title":"가지마다 다른 흔들림 (wind_sway가 있을 때, 0이면 통째로)"}
    }})J");
  add("light", "광원", "점·스포트·방향·사각 면광·원판 면광·하늘 광원. 노드의 -Y로 비추고 +X가 면광의 가로다", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "type":{"type":"string","enum":["point","spot","directional","rect","disk","sky"],"default":"point","title":"종류"},
      "color":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"default":[1,0.95,0.85],"title":"색","x-widget":"color"},
      "use_temperature":{"type":"boolean","default":false,"title":"색온도로 색 정하기"},
      "temperature":{"type":"number","minimum":1000,"maximum":20000,"default":6500,"title":"색온도(K)"},
      "intensity":{"type":"number","minimum":0,"maximum":1000000,"default":800,"title":"세기"},
      "unit":{"type":"string","enum":["lm","cd","lux"],"default":"lm","title":"세기 단위 (루멘, 칸델라, 럭스)"},
      "range":{"type":"number","exclusiveMinimum":0,"maximum":10000,"default":20,"title":"닿는 거리(m)","x-unit":"length"},
      "cone_deg":{"type":"number","minimum":1,"maximum":179,"default":45,"title":"스포트 바깥 각(도)"},
      "inner_deg":{"type":"number","minimum":0,"maximum":179,"default":30,"title":"스포트 안쪽 각(도)"},
      "width":{"type":"number","exclusiveMinimum":0,"maximum":1000,"default":1,"title":"면광 가로 (원판은 지름, m)","x-unit":"length"},
      "height":{"type":"number","exclusiveMinimum":0,"maximum":1000,"default":1,"title":"면광 세로(m)","x-unit":"length"},
      "cast_shadow":{"type":"boolean","default":false,"title":"그림자 드리우기"},
      "shadow_resolution":{"type":"integer","enum":[256,512,1024,2048,4096],"default":1024,"title":"그림자 해상도"},
      "shadow_distance":{"type":"number","minimum":1,"maximum":10000,"default":100,"title":"그림자 거리(m)","x-unit":"length"},
      "enabled":{"type":"boolean","default":true,"title":"켜기"}
    }})J");
  add("camera", "카메라", "원근 카메라", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "fov":{"type":"number","minimum":10,"maximum":120,"default":60,"title":"시야각(도)"},
      "near":{"type":"number","exclusiveMinimum":0,"default":0.1,"title":"가까운 면(m)"},
      "far":{"type":"number","exclusiveMinimum":0,"default":5000,"title":"먼 면(m)"}
    }})J");
  add("layout", "오토 레이아웃", "자식을 한 방향으로 간격을 두고 자동으로 늘어놓는다 (넣고 빼면 다시 자리 잡음)", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "direction":{"type":"string","enum":["x","y","z"],"default":"x","title":"방향 (축)"},
      "gap":{"type":"number","minimum":0,"maximum":100000,"default":0.5,"title":"간격(m)","x-unit":"length"},
      "padding":{"type":"number","minimum":0,"maximum":100000,"default":0,"title":"여백(m)","x-unit":"length"},
      "justify":{"type":"string","enum":["start","center","end"],"default":"start","title":"줄 맞춤 (방향 쪽)"},
      "align":{"type":"string","enum":["start","center","end"],"default":"center","title":"옆 맞춤 (다른 축)"},
      "align_y":{"type":"string","enum":["start","center","end","keep"],"default":"start","title":"높이 맞춤 (방향이 y가 아닐 때)"},
      "reverse":{"type":"boolean","default":false,"title":"거꾸로"},
      "enabled":{"type":"boolean","default":true,"title":"켜기"}
    }})J");
  add("array", "배열", "첫 자식을 원본으로 규칙대로 복제한다 (값을 고치면 다시 만듦, 굽기로 보통 노드로)", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "mode":{"type":"string","enum":["linear","grid","radial","path","scatter"],"default":"linear","title":"방식 (줄·격자·둥글게·경로·흩뿌리기)"},
      "count":{"type":"integer","minimum":1,"maximum":10000,"default":3,"title":"개수 (줄·둥글게·경로·흩뿌리기)"},
      "offset":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[2,0,0],"title":"간격 (줄)","x-unit":"length"},
      "counts":{"type":"array","items":{"type":"integer","minimum":1,"maximum":1000},"minItems":3,"maxItems":3,"default":[3,1,3],"title":"개수 x·y·z (격자)"},
      "spacing":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[2,2,2],"title":"간격 x·y·z (격자)","x-unit":"length"},
      "axis":{"type":"string","enum":["x","y","z"],"default":"y","title":"돌리는 축 (둥글게)"},
      "angle":{"type":"number","minimum":-3600,"maximum":3600,"default":360,"title":"펼칠 각(도, 둥글게)"},
      "curve":{"type":"integer","minimum":0,"default":0,"title":"곡선 노드 id (경로)"},
      "step":{"type":"number","minimum":0,"maximum":100000,"default":0,"title":"경로 간격(m, 0이면 개수로 고르게)","x-unit":"length"},
      "follow":{"type":"boolean","default":true,"title":"곡선 방향으로 돌리기 (경로)"},
      "area":{"type":"array","items":{"type":"number","minimum":0},"minItems":3,"maxItems":3,"default":[10,0,10],"title":"영역 가로·높이·세로 (흩뿌리기)","x-unit":"length"},
      "density":{"type":"number","minimum":0,"maximum":100,"default":0,"title":"밀도(m²당, 0이면 개수, 흩뿌리기)"},
      "seed":{"type":"integer","minimum":0,"maximum":2147483647,"default":1,"title":"씨앗 (흩뿌리기)"},
      "rotate_jitter":{"type":"number","minimum":0,"maximum":180,"default":180,"title":"회전 흔들기(도, 흩뿌리기)"},
      "scale_jitter":{"type":"number","minimum":0,"maximum":0.95,"default":0.2,"title":"크기 흔들기 (흩뿌리기)"},
      "built":{"type":"string","default":"","title":"만든 때의 값","x-hidden":true}
    }})J");
  add("array_item", "배열 복제본", "배열이 만든 복제본 (배열 값을 고치면 다시 만들어진다)", R"J({
    "type":"object","additionalProperties":false,
    "properties":{"index":{"type":"integer","minimum":0,"default":0,"title":"번호"}}})J");
  add("curve", "곡선", "점을 잇는 곡선 (배열 경로, 도로 등). 점은 노드 안 좌표", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "points":{"type":"array","items":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},"minItems":2,"maxItems":10000,
                "default":[[0,0,0],[5,0,0],[10,0,5]],"title":"점","x-unit":"length"},
      "closed":{"type":"boolean","default":false,"title":"닫힌 곡선"},
      "smooth":{"type":"boolean","default":true,"title":"부드럽게 (캣멀롬)"}
    }})J");
  add("decal", "데칼", "낙서·얼룩·도로 표시: 상자 안 표면(메시·도시·땅)에 재질 그림을 위(+y)에서 내려 비춰 붙인다", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "material":{"type":"string","maxLength":64,"default":"","title":"재질","x-asset":"material"},
      "color":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"default":[1,1,1],"title":"색","x-widget":"color"},
      "size":{"type":"array","items":{"type":"number","exclusiveMinimum":0,"maximum":100000},"minItems":2,"maxItems":2,"default":[1,1],"title":"가로·세로(m)","x-unit":"length"},
      "depth":{"type":"number","exclusiveMinimum":0,"maximum":100000,"default":0.5,"title":"비추는 두께(m)","x-unit":"length"},
      "opacity":{"type":"number","minimum":0,"maximum":1,"default":1,"title":"불투명도"},
      "angle":{"type":"number","minimum":0,"maximum":180,"default":80,"title":"놓을 면의 최대 기울기(도)"},
      "world":{"type":"boolean","default":true,"title":"도시·땅에도 놓기"}
    }})J");
  add("post_volume", "후처리 구역", "상자 안(밖으로 섞이는 거리까지)에서 블룸·노출·채도·대비·색온도·색 곱하기·비네트를 바꾼다. "
      "set_* 를 켠 값만 바꾸고, 우선순위가 높은 구역이 나중에 덮는다", post_volume_schema());
  add("weather_zone", "날씨 구역", "상자 안(밖으로 섞이는 거리까지)에서 전체 날씨 대신 이 구역의 미리 설정 날씨를 쓴다 "
      "(산 위만 눈, 사막만 모래바람). 우선순위가 높은 구역이 나중에 덮는다. 전체 날씨는 weather.* 명령",
      weather_zone_schema());
  add("particle_emitter", "입자 방출기", "노드 자리에서 GPU 입자(연기·불·불꽃·먼지·김·분수·낙엽·불티)를 낸다. 바람(wind.*)을 따른다. "
      "미리 설정은 particles.preset, 한꺼번에 내기는 particles.burst", particle_emitter_schema());
  add("fire", "불 영역", "노드 로컬 XZ 판(크기 = 노드 크기 x·z)을 칸으로 나눠 불이 바람·젖음을 따라 번지고 비에 꺼진다. "
      "불은 fire.ignite·fx.explode가 붙이고 fire.extinguish가 끈다 (타는 상태는 저장하지 않는다)", fire_schema());
  add("tracks", "지나간 자국", "눈이 쌓인 곳을 노드가 지나가면(플레이·애니메이션·끌기) 발자국·바큇자국·끌린 자국을 남긴다. 눈이 오면 메워진다. "
      "손으로 찍기는 snow.track (자국은 저장하지 않는다)", tracks_schema());
  add("flammable", "불에 타기", "메시 겉면이 불에 탄다. 가까이서 타는 불 영역·다른 메시·건물에서 옮아 붙어 겉면을 타고(위쪽으로 더 잘) 번지고, "
      "다 탄 자리에는 검댕이 남는다. fire.ignite로 바로 붙일 수도 있다 (타는 상태는 저장하지 않는다)", flammable_schema());
  add("water", "물", "바다(끝없는 수면, 노드 높이)·호수·강·폭포(노드 로컬 XZ 판, 크기 = 노드 크기 x·z, 흐름은 -Z 쪽). "
      "파도는 바람(wind.*)을 따른다. 미리 설정은 water.preset, 수면 높이는 water.height", water_schema());
  add("wake", "물결 일으키기", "노드가 물에 닿은 채 움직이거나(배, 헤엄치는 사람) 물에 떨어지면 물결과 거품을 남긴다. 크기는 노드 상자, 세기는 잠긴 깊이를 따른다. "
      "물결은 카메라 둘레에서만 보이고 저장하지 않는다. 손으로 일으키기는 water.splash", wake_schema());
  add("probe_volume", "프로브 볼륨", "상자(노드 위치 가운데, 축에 맞춤) 안에 축마다 counts개씩 프로브를 놓고, 프로브마다 둘레를 그려 "
      "조도를 굽는다. 상자 안 표면은 하늘 환경광 대신 이 조도를 쓴다 (가림·튕긴 빛). 켜진 것 중 첫째만 쓴다. 다시 굽기는 probe.bake",
      probe_volume_schema());
  add("collider", "충돌체", "물리가 쓰는 모양: box·sphere·convex(볼록 껍질)·mesh(삼각형 그대로, 움직이는 몸체에서는 볼록). "
      "값은 노드 안 좌표. 없으면 메시를 감싸는 상자(구 도형은 구). physics.collider.fit이 메시에 맞춰 채운다", collider_schema());
  add("animator", "애니메이터", "이 노드와 아래 노드의 동작: 클립(키 묶음), 타임라인 트랙, 지금 시각, 재생 범위, 자동 키. "
      "고치는 것은 anim.* 명령 (prism.anim 플러그인)", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "time":{"type":"number","minimum":0,"default":0,"title":"지금 시각(초)"},
      "view":{"type":"string","enum":["clip","timeline"],"default":"clip","title":"보기 (clip: 고른 클립, timeline: 트랙 합성)"},
      "active":{"type":"integer","minimum":0,"default":0,"title":"키를 찍는 클립"},
      "range":{"type":"array","items":{"type":"number","minimum":0},"minItems":2,"maxItems":2,"default":[0,0],"title":"재생 범위(초, 끝이 시작보다 작거나 같으면 전체)"},
      "loop":{"type":"boolean","default":true,"title":"되풀이"},
      "auto_key":{"type":"boolean","default":false,"title":"자동 키"},
      "ik":{"type":"boolean","default":false,"title":"손발 끝 끌면 IK"},
      "autoplay":{"type":"string","maxLength":80,"default":"","title":"게임이 시작될 때 재생할 클립"},
      "tolerance":{"type":"object","title":"기본자세 허용치","x-hidden":true,"default":{"deg":0.5,"m":0.001},
        "properties":{"deg":{"type":"number","minimum":0,"maximum":45},"m":{"type":"number","minimum":0,"maximum":1}}},
      "clips":{"type":"array","default":[],"title":"클립","x-hidden":true,"items":{"type":"object"}},
      "tracks":{"type":"array","default":[],"title":"트랙","x-hidden":true,"items":{"type":"object"}},
      "rest":{"type":"object","default":{},"title":"바인드 포즈","x-hidden":true}
    }})J");
  add("skin", "뼈대 메시", "메시 정점이 뼈(관절 노드)를 따라 굽는다. joints는 root_up 단계 위 노드에서 이름으로 내려가는 경로, "
      "inverse_bind는 뼈마다 역바인드 행렬(3×3 행 우선 + 이동 = 12개)", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "root_up":{"type":"integer","minimum":0,"maximum":1000,"default":1,"title":"경로 기준 노드 (몇 단계 위)"},
      "joints":{"type":"array","items":{"type":"string"},"default":[],"title":"뼈 경로","x-hidden":true},
      "inverse_bind":{"type":"array","items":{"type":"array","items":{"type":"number"},"minItems":12,"maxItems":12},"default":[],"title":"역바인드","x-hidden":true}
    }})J");
  add("sound", "소리", "공간 소리 (343·344): 가까운 거리 안은 다 들리고, 먼 거리까지 줄어 그 밖은 안 들린다. 듣는 자리는 카메라. "
      "clip은 .wav 경로 또는 내장 tone:440·noise·hum·chime. 재생·멈춤은 audio.play·audio.stop", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "clip":{"type":"string","maxLength":1024,"default":"tone:440","title":"소리 (.wav 또는 내장)"},
      "volume":{"type":"number","minimum":0,"maximum":4,"default":0.8,"title":"크기"},
      "loop":{"type":"boolean","default":true,"title":"되풀이"},
      "min_distance":{"type":"number","minimum":0,"maximum":100000,"default":2,"title":"다 들리는 거리(m)","x-unit":"length"},
      "max_distance":{"type":"number","minimum":0.01,"maximum":100000,"default":25,"title":"안 들리는 거리(m)","x-unit":"length"},
      "autoplay":{"type":"boolean","default":false,"title":"플레이할 때 저절로 재생"},
      "enabled":{"type":"boolean","default":true,"title":"켬"}
    }})J");
  add("agent", "에이전트", "게임에서 길을 찾아 걷는 캐릭터의 값. 스크립트의 node.agent()가 읽는다. 어디로 갈지는 스크립트가 agent.goTo로 정한다", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "speed":{"type":"number","minimum":0,"maximum":100,"default":3.5,"title":"빠르기(m/s)"},
      "accel":{"type":"number","minimum":0.1,"maximum":1000,"default":20,"title":"빨라지는 정도(m/s²)"},
      "turn":{"type":"number","minimum":0,"maximum":100000,"default":540,"title":"도는 빠르기(도/s, 0이면 안 돌린다)"},
      "reach":{"type":"number","minimum":0.01,"maximum":1000,"default":0.3,"title":"닿은 것으로 볼 거리(m)","x-unit":"length"},
      "radius":{"type":"number","minimum":0.05,"maximum":10,"default":0.35,"title":"몸 반지름(m)","x-unit":"length"},
      "height":{"type":"number","minimum":0.1,"maximum":50,"default":1.75,"title":"키(m)","x-unit":"length"},
      "avoid":{"type":"boolean","default":true,"title":"서로 피하기"}
    }})J");
  add("navigation", "길 찾기", "걸을 수 있는 곳(300·301)·차로(302)·군중(303) 설정. nav.set·nav.lanes.*로 고친다. "
      "칸 크기·에이전트 반지름·높이·오를 수 있는 기울기·계단 높이, 만들 범위(가운데·한 변), 끈 차로와 더한 차로", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "use_city":{"type":"boolean","default":true,"title":"도시 땅·도로·건물 쓰기"},
      "center":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2,"default":[0,0],"title":"범위 가운데 (x, z)"},
      "size":{"type":"number","minimum":8,"maximum":2048,"default":128,"title":"범위 한 변(m)","x-unit":"length"},
      "cell":{"type":"number","minimum":0.1,"maximum":4,"default":0.5,"title":"칸 크기(m)","x-unit":"length"},
      "agent_radius":{"type":"number","minimum":0,"maximum":5,"default":0.35,"title":"사람 반지름(m)","x-unit":"length"},
      "agent_height":{"type":"number","minimum":0.2,"maximum":10,"default":1.8,"title":"사람 키(m)","x-unit":"length"},
      "max_slope":{"type":"number","minimum":0,"maximum":10,"default":0.6,"title":"오를 수 있는 기울기(높이/거리)"},
      "max_step":{"type":"number","minimum":0,"maximum":5,"default":0.35,"title":"넘는 턱 높이(m)","x-unit":"length"},
      "lanes_off":{"type":"array","maxItems":20000,"items":{"type":"string","maxLength":64},"default":[],"title":"끈 차로","x-hidden":true},
      "lanes_add":{"type":"array","maxItems":5000,"default":[],"title":"더한 차로","x-hidden":true,
        "items":{"type":"object","additionalProperties":false,"required":["a","b"],
          "properties":{"a":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},
                        "b":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},
                        "two_way":{"type":"boolean","default":false}}}}
    }})J");
  add("lod", "LOD 단계", "카메라가 멀어지면 줄인 메시로 바꿔 그린다. 단계마다 남길 삼각형 비율과 바꾸기 시작할 거리", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "levels":{"type":"array","maxItems":4,"title":"단계","default":[{"ratio":0.5,"distance":30},{"ratio":0.25,"distance":80}],
        "items":{"type":"object","additionalProperties":false,"required":["ratio","distance"],
          "properties":{"ratio":{"type":"number","minimum":0.001,"maximum":1,"default":0.5,"title":"삼각형 비율"},
                        "distance":{"type":"number","minimum":0,"maximum":100000,"default":30,"title":"거리(m)","x-unit":"length"}}}}
    }})J");
  add("painted", "칠해 놓은 것", "칠해 놓기 붓이 놓은 노드 (같은 붓 지우개가 이것만 걷는다)", R"J({
    "type":"object","additionalProperties":false,
    "properties":{"brush":{"type":"string","maxLength":80,"default":"","title":"붓"}}})J");
  add("paint_layer", "칠해 놓기 묶음", "칠해 놓기 붓이 놓은 노드를 담는 묶음", R"J({
    "type":"object","additionalProperties":false,"properties":{}})J");
  add("tag", "태그", "찾기와 묶기에 쓰는 이름표", R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "tags":{"type":"array","items":{"type":"string","minLength":1,"maxLength":40},"default":[],"title":"태그"},
      "note":{"type":"string","maxLength":2000,"default":"","title":"메모"}
    }})J");
}

void Editor::Impl::register_commands() {
  Editor& E = ed;
  default_keys = {
      {"edit.undo", {"Ctrl+Z"}},          {"edit.redo", {"Ctrl+Shift+Z", "Ctrl+Y"}},
      {"scene.duplicate", {"Ctrl+D"}},    {"scene.delete", {"Delete", "Backspace"}},
      {"scene.copy", {"Ctrl+C"}},         {"scene.paste", {"Ctrl+V"}},
      {"ui.palette", {"Ctrl+K"}},         {"ui.help", {"F1"}},
      {"selection.clear", {"Escape"}},   {"selection.all", {"Ctrl+A"}},
      {"selection.invert", {"Ctrl+I"}},
  };

  // ---------------- 씬 ----------------
  def("scene.list", "씬 목록과 각 씬의 노드 수, 지금 연 씬",
      R"J({"type":"object","title":"씬 목록","x-readonly":true,"additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json list = Json::array();
        for (auto& n : E.scene_order_) {
          Json s = Json::object();
          s.set("name", n);
          s.set("nodes", double(E.scene(n)->size()));
          s.set("active", n == E.active_);
          list.push(std::move(s));
        }
        Json r = Json::object();
        r.set("scenes", std::move(list));
        r.set("active", E.active_);
        return ok(std::move(r));
      });

  def("scene.new", "새 빈 씬을 만들고 연다",
      R"J({"type":"object","title":"새 씬","x-group":"scene","additionalProperties":false,"required":["name"],
          "properties":{"name":{"type":"string","minLength":1,"maxLength":80,"title":"씬 이름"}}})J",
      [this, &E](const Json& a) {
        const std::string name = a.str("name");
        if (!create_scene(name)) return err("이미 있는 씬: " + name);
        E.active_ = name;
        E.set_selection({});
        E.set_label("새 씬: " + name);
        Json r = Json::object();
        r.set("name", name);
        return ok(std::move(r));
      });

  def("scene.remove", "씬을 지운다(되돌리기 가능). 마지막 씬은 지울 수 없다",
      R"J({"type":"object","title":"씬 지우기","additionalProperties":false,"required":["name"],
          "properties":{"name":{"type":"string","minLength":1,"title":"씬 이름"}}})J",
      [this, &E](const Json& a) {
        const std::string name = a.str("name");
        if (!E.scene(name)) return err("없는 씬: " + name);
        if (E.scene_order_.size() == 1) return err("마지막 씬은 지울 수 없음");
        remove_scene(name);
        E.set_label("씬 지우기: " + name);
        return ok();
      });

  def("scene.open", "다른 씬으로 바꿔 연다",
      R"J({"type":"object","title":"씬 열기","x-history":false,"additionalProperties":false,"required":["name"],
          "properties":{"name":{"type":"string","minLength":1,"title":"씬 이름"}}})J",
      [&E](const Json& a) {
        const std::string name = a.str("name");
        if (!E.scene(name)) return err("없는 씬: " + name);
        if (E.active_ != name) {
          E.active_ = name;
          E.set_selection({});
        }
        Json r = Json::object();
        r.set("active", name);
        return ok(std::move(r));
      });

  def("scene.tree", "씬의 노드 나무: id, 이름, 컴포넌트 이름, 자식. city는 씬에 도시가 있는지",
      R"J({"type":"object","title":"노드 나무","x-readonly":true,"additionalProperties":false,
          "properties":{"scene":{"type":"string","title":"씬 이름(없으면 지금 씬)"},
                        "depth":{"type":"integer","minimum":1,"maximum":64,"default":64,"title":"깊이"},
                        "flags":{"type":"boolean","default":false,"title":"노드마다 자기 숨김·잠금·클릭 막기(hidden, locked, unpickable)도 넣기"}}})J",
      [&E](const Json& a) {
        Scene* sc = a.has("scene") ? E.scene(a.str("scene")) : &E.scene();
        if (!sc) return err("없는 씬: " + a.str("scene"));
        const int depth = int(a.num("depth", 64));
        const bool flags = a.flag("flags", false);
        std::function<Json(NodeId, int)> walk = [&](NodeId id, int d) {
          const Node* n = sc->get(id);
          Json j = Json::object();
          j.set("id", double(id));
          j.set("name", n->name);
          if (flags) {
            const NodeFlags f = own_flags(*n);
            if (f.hidden) j.set("hidden", true);
            if (f.locked) j.set("locked", true);
            if (f.unpickable) j.set("unpickable", true);
          }
          Json comps = Json::array();
          for (auto& [k, v] : n->components.obj()) comps.push(k);
          j.set("components", std::move(comps));
          Json ch = Json::array();
          if (d < depth)
            for (NodeId c : n->children) ch.push(walk(c, d + 1));
          else if (!n->children.empty())
            j.set("more", double(n->children.size()));
          j.set("children", std::move(ch));
          return j;
        };
        Json roots = Json::array();
        for (NodeId id : sc->roots()) roots.push(walk(id, 1));
        Json r = Json::object();
        r.set("scene", sc->name());
        r.set("nodes", std::move(roots));
        r.set("city", sc->city().is_obj());
        return ok(std::move(r));
      });

  def("scene.node", "노드 하나의 모든 값(이름, 부모, 자식, 컴포넌트)",
      R"J({"type":"object","title":"노드 보기","x-readonly":true,"additionalProperties":false,"required":["id"],
          "properties":{"id":{"type":"integer","minimum":1,"title":"노드 id"},"scene":{"type":"string"}}})J",
      [&E](const Json& a) {
        Scene* sc = a.has("scene") ? E.scene(a.str("scene")) : &E.scene();
        if (!sc) return err("없는 씬");
        Json n = sc->node_json(NodeId(a.num("id", 0)));
        if (n.is_null()) return err("없는 노드: " + std::to_string(NodeId(a.num("id", 0))));
        return ok(std::move(n));
      });

  def("scene.create", "노드를 만든다. shape로 기본 도형·광원·카메라를 고르고, 만든 노드를 고른다",
      R"J({"type":"object","title":"노드 만들기","x-context":["scene"],"additionalProperties":false,
          "properties":{
            "name":{"type":"string","minLength":1,"maxLength":120,"title":"이름"},
            "shape":{"type":"string","enum":["empty","box","sphere","plane","cylinder","cone","stairs","ramp","block","light","camera","sound","curve","decal","post_volume","probe_volume","weather_zone","particle_emitter","water","fire","cloth","rope"],"default":"box","title":"종류"},
            "parent":{"type":"integer","minimum":0,"title":"부모 id(0이면 맨 위)"},
            "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"위치"},
            "components":{"type":"object","title":"더 넣을 컴포넌트"},
            "select":{"type":"boolean","default":true,"title":"만든 뒤 고르기"}}})J",
      [&E](const Json& a) {
        const std::string shape = a.str("shape", "box");
        static const std::map<std::string, std::string> kNames = {
            {"empty", "빈 노드"}, {"box", "상자"},   {"sphere", "구"},     {"plane", "판"},
            {"cylinder", "원기둥"}, {"cone", "원뿔"}, {"stairs", "계단"}, {"ramp", "경사로"},
            {"block", "회색 블록"}, {"light", "광원"}, {"camera", "카메라"}, {"sound", "소리"}, {"curve", "곡선"}, {"decal", "데칼"},
            {"post_volume", "후처리 구역"}, {"probe_volume", "프로브 볼륨"}, {"weather_zone", "날씨 구역"}, {"particle_emitter", "입자 방출기"}, {"water", "물"}, {"fire", "불 영역"}, {"cloth", "천"}, {"rope", "밧줄"}};
        Json comps = Json::object();
        Json tr = schema_defaults(E.component_types_.at("transform").schema);
        if (a["position"].is_arr()) tr.set("position", a["position"]);
        comps.set("transform", std::move(tr));
        if (shape == "light") comps.set("light", schema_defaults(E.component_types_.at("light").schema));
        else if (shape == "camera") comps.set("camera", schema_defaults(E.component_types_.at("camera").schema));
        else if (shape == "sound") comps.set("sound", schema_defaults(E.component_types_.at("sound").schema));
        else if (shape == "curve") comps.set("curve", schema_defaults(E.component_types_.at("curve").schema));
        else if (shape == "decal") comps.set("decal", schema_defaults(E.component_types_.at("decal").schema));
        else if (shape == "post_volume") comps.set("post_volume", schema_defaults(E.component_types_.at("post_volume").schema));
        else if (shape == "probe_volume") comps.set("probe_volume", schema_defaults(E.component_types_.at("probe_volume").schema));
        else if (shape == "weather_zone") comps.set("weather_zone", schema_defaults(E.component_types_.at("weather_zone").schema));
        else if (shape == "particle_emitter") comps.set("particle_emitter", schema_defaults(E.component_types_.at("particle_emitter").schema));
        else if (shape == "fire") {  // 불 영역: 20 m 판
          comps.set("fire", schema_defaults(E.component_types_.at("fire").schema));
          Json t = comps["transform"];
          static constexpr double kSize[3] = {20.0, 1.0, 20.0};
          t.set("scale", Json::numbers(std::begin(kSize), std::end(kSize)));
          comps.set("transform", std::move(t));
        } else if (shape == "water") {  // 물: 20 m 판 호수 (바다는 water.preset ocean이나 components.water.kind)
          comps.set("water", schema_defaults(E.component_types_.at("water").schema));
          Json t = comps["transform"];
          static constexpr double kSize[3] = {20.0, 1.0, 20.0};
          t.set("scale", Json::numbers(std::begin(kSize), std::end(kSize)));
          comps.set("transform", std::move(t));
        }
        else if (shape == "cloth" || shape == "rope") {
          comps.set(shape, schema_defaults(E.component_types_.at(shape).schema));
          Json m = schema_defaults(E.component_types_.at("mesh").schema);
          m.set("shape", "plane");
          comps.set("mesh", std::move(m));
        }
        else if (shape != "empty") {
          Json m = schema_defaults(E.component_types_.at("mesh").schema);
          m.set("shape", shape == "block" ? "box" : shape);
          if (shape == "block") {  // 레벨 스케치용: 회색, '블록' 태그 (나중에 진짜 에셋으로 바꾼다)
            static constexpr double kGray[3] = {0.45, 0.45, 0.47}, kSize[3] = {2.0, 2.0, 2.0};
            m.set("color", Json::numbers(std::begin(kGray), std::end(kGray)));
            m.set("size", Json::numbers(std::begin(kSize), std::end(kSize)));
            Json t = schema_defaults(E.component_types_.at("tag").schema);
            Json tags = Json::array();
            tags.push("블록");
            t.set("tags", tags);
            comps.set("tag", std::move(t));
          }
          comps.set("mesh", std::move(m));
        }
        if (const Json& extra = a["components"]; extra.is_obj()) {
          for (auto& [k, v] : extra.obj()) {
            auto it = E.component_types_.find(k);
            if (it != E.component_types_.end()) {
              Json merged = comps.has(k) ? comps[k] : schema_defaults(it->second.schema);
              if (v.is_obj())
                for (auto& [pk, pv] : v.obj()) merged.set(pk, pv);
              if (auto issues = check_schema(it->second.schema, merged); !issues.empty())
                return err(k + ": " + issues_text(issues));
              comps.set(k, std::move(merged));
            } else {
              comps.set(k, v);
            }
          }
        }
        const NodeId parent = NodeId(a.num("parent", 0));
        if (parent && !E.scene().has(parent)) return err("없는 부모: " + std::to_string(parent));
        const std::string name = a.str("name", kNames.count(shape) ? kNames.at(shape) : "노드");
        const NodeId id = E.scene().create(name, parent, std::move(comps));
        if (!id) return err("노드를 만들지 못함");
        if (a.flag("select", true)) E.set_selection({id});
        E.set_label("만들기: " + name);
        Json r = Json::object();
        r.set("id", double(id));
        r.set("name", name);
        return ok(std::move(r));
      });

  def("scene.delete", "노드를 아래 노드까지 지운다(되돌리기 가능). ids가 없으면 고른 것 (도시를 골랐으면 도시를 통째로)",
      R"J({"type":"object","title":"지우기","x-context":["node"],"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1},"title":"노드 id"}}})J",
      [this, &E](const Json& a) {
        auto ids = E.scene().top_level(ids_or_selection(a));
        if (ids.empty() && !a.has("ids") && E.city_selected()) {
          std::string error;
          E.run("city.remove", Json::object(), "editor", &error);  // 같은 되돌리기 칸에 들어간다
          if (!error.empty()) return err(error);
          E.set_label("도시 지우기");
          Json r = Json::object();
          r.set("removed", 0.0);
          r.set("city", true);
          return ok(std::move(r));
        }
        if (ids.empty()) return err("지울 노드가 없음 (고른 것도 없음)");
        for (NodeId id : ids)
          if (auto name = first_locked(E.scene(), E.scene().subtree(id)); !name.empty())
            return err("잠긴 노드는 지울 수 없음: " + name + " (자물쇠를 풀면 됨)");
        size_t count = 0;
        const std::string first = E.scene().get(ids[0])->name;
        for (NodeId id : ids) {
          count += E.scene().subtree(id).size();
          E.scene().remove(id);
        }
        E.prune_selection();
        E.set_label(ids.size() == 1 ? "지우기: " + first : "노드 " + std::to_string(ids.size()) + "개 지우기");
        Json r = Json::object();
        r.set("removed", double(count));
        return ok(std::move(r));
      });

  def("scene.duplicate", "노드를 같은 자리(또는 offset만큼 옮긴 자리)에 복사하고, 복사본을 고른다",
      R"J({"type":"object","title":"복제","x-context":["node"],"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "offset":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"옮길 거리"}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        if (ids.empty()) return err("복제할 노드가 없음 (고른 것도 없음)");
        std::vector<NodeId> made;
        for (NodeId id : ids) {
          Json tree = sc.export_subtree(id);
          if (const Json& off = a["offset"]; off.is_arr()) {
            Json comps = tree["components"];
            Json tr = comps["transform"].is_obj() ? comps["transform"] : Json::object();
            Json pos = tr["position"].is_arr() ? tr["position"] : Json::parse("[0,0,0]");
            for (size_t k = 0; k < 3; ++k) pos.arr()[k] = Json(pos.arr()[k].as_num() + off.arr()[k].as_num());
            tr.set("position", std::move(pos));
            comps.set("transform", std::move(tr));
            tree.set("components", std::move(comps));
          }
          const Node* n = sc.get(id);
          made.push_back(sc.import_subtree(tree, n->parent, sc.index_in_parent(id) + 1));
        }
        E.set_selection(made);
        E.set_label(made.size() == 1 ? "복제: " + sc.get(made[0])->name : "노드 " + std::to_string(made.size()) + "개 복제");
        Json r = Json::object();
        r.set("ids", ids_json(made));
        return ok(std::move(r));
      });

  def("scene.rename", "노드 이름을 바꾼다",
      R"J({"type":"object","title":"이름 바꾸기","x-context":["node"],"additionalProperties":false,"required":["id","name"],
          "properties":{"id":{"type":"integer","minimum":1},"name":{"type":"string","minLength":1,"maxLength":120,"title":"새 이름"}}})J",
      [&E](const Json& a) {
        const NodeId id = NodeId(a.num("id", 0));
        const Node* n = E.scene().get(id);
        if (!n) return err("없는 노드: " + std::to_string(id));
        const std::string old = n->name;
        E.scene().rename(id, a.str("name"));
        E.set_label("이름 바꾸기: " + old + " → " + a.str("name"));
        return ok();
      });

  def("scene.reparent", "노드를 다른 부모 아래로 옮긴다(0이면 맨 위). 자기 아래로는 못 옮긴다",
      R"J({"type":"object","title":"부모 바꾸기","additionalProperties":false,"required":["parent"],
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "parent":{"type":"integer","minimum":0},
                        "index":{"type":"integer","minimum":0,"title":"형제 사이 자리"},
                        "keep_world":{"type":"boolean","default":false,"title":"월드 자리 지키기"}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        const NodeId parent = NodeId(a.num("parent", 0));
        if (ids.empty()) return err("옮길 노드가 없음");
        if (parent && !sc.has(parent)) return err("없는 부모: " + std::to_string(parent));
        int index = a.has("index") ? int(a.num("index", 0)) : -1;
        const bool keep = a.flag("keep_world", false);
        for (NodeId id : ids) {
          if (parent && sc.is_ancestor(id, parent)) return err("노드를 자기 아래로 옮길 수 없음");
          const bool moved = keep ? reparent_keep_world(sc, id, parent, index) : sc.reparent(id, parent, index);
          if (!moved) return err("옮기지 못함: " + std::to_string(id));
          if (index >= 0) ++index;
        }
        E.set_label("노드 " + std::to_string(ids.size()) + "개 부모 바꾸기");
        return ok();
      });

  def("scene.copy", "노드를 복사해 둔다(다른 씬에 붙여 넣을 수 있다)",
      R"J({"type":"object","title":"복사","x-context":["node"],"x-history":false,"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        if (ids.empty()) return err("복사할 노드가 없음 (고른 것도 없음)");
        clipboard = Json::array();
        for (NodeId id : ids) clipboard.push(sc.export_subtree(id));
        Json r = Json::object();
        r.set("count", double(ids.size()));
        r.set("scene", sc.name());
        return ok(std::move(r));
      });

  auto paste_into = [this, &E](Scene& target, NodeId parent, const Json& trees, const Json& offset) {
    std::vector<NodeId> made;
    for (auto& t : trees.arr()) {
      Json tree = t;
      if (offset.is_arr()) {
        Json comps = tree["components"];
        Json tr = comps["transform"].is_obj() ? comps["transform"] : Json::object();
        Json pos = tr["position"].is_arr() ? tr["position"] : Json::parse("[0,0,0]");
        for (size_t k = 0; k < 3; ++k) pos.arr()[k] = Json(pos.arr()[k].as_num() + offset.arr()[k].as_num());
        tr.set("position", std::move(pos));
        comps.set("transform", std::move(tr));
        tree.set("components", std::move(comps));
      }
      made.push_back(target.import_subtree(tree, parent));
    }
    if (&target == &E.scene()) E.set_selection(made);
    (void)this;
    return made;
  };

  def("scene.paste", "복사해 둔 노드를 붙여 넣는다. scene을 주면 그 씬에 넣는다",
      R"J({"type":"object","title":"붙여넣기","x-context":["scene","node"],"additionalProperties":false,
          "properties":{"scene":{"type":"string","title":"넣을 씬(없으면 지금 씬)"},
                        "parent":{"type":"integer","minimum":0},
                        "offset":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3}}})J",
      [this, &E, paste_into](const Json& a) {
        if (!clipboard.is_arr() || clipboard.arr().empty()) return err("복사해 둔 노드가 없음");
        Scene* target = a.has("scene") ? E.scene(a.str("scene")) : &E.scene();
        if (!target) return err("없는 씬: " + a.str("scene"));
        const NodeId parent = NodeId(a.num("parent", 0));
        if (parent && !target->has(parent)) return err("없는 부모: " + std::to_string(parent));
        auto made = paste_into(*target, parent, clipboard, a["offset"]);
        E.set_label("노드 " + std::to_string(made.size()) + "개 붙여넣기" +
                    (target == &E.scene() ? std::string() : " → " + target->name()));
        Json r = Json::object();
        r.set("ids", ids_json(made));
        r.set("scene", target->name());
        return ok(std::move(r));
      });

  def("scene.copyto", "노드를 다른 씬으로 바로 복사한다",
      R"J({"type":"object","title":"다른 씬으로 복사","x-context":["node"],"additionalProperties":false,"required":["scene"],
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "scene":{"type":"string","minLength":1,"title":"넣을 씬"}}})J",
      [this, &E, paste_into](const Json& a) {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        if (ids.empty()) return err("복사할 노드가 없음 (고른 것도 없음)");
        Scene* target = E.scene(a.str("scene"));
        if (!target) return err("없는 씬: " + a.str("scene"));
        Json trees = Json::array();
        for (NodeId id : ids) trees.push(sc.export_subtree(id));
        auto made = paste_into(*target, 0, trees, Json(nullptr));
        E.set_label("노드 " + std::to_string(made.size()) + "개를 " + target->name() + "에 복사");
        Json r = Json::object();
        r.set("ids", ids_json(made));
        r.set("scene", target->name());
        return ok(std::move(r));
      });

  // ---------------- 컴포넌트·인스펙터 ----------------
  def("scene.set", "노드들의 컴포넌트 값을 바꾼다. key를 주면 그 칸만, 없으면 value 객체의 칸들을 합친다",
      R"J({"type":"object","title":"값 바꾸기","additionalProperties":false,"required":["component","value"],
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "component":{"type":"string","minLength":1},
                        "key":{"type":"string","minLength":1},
                        "value":{}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        auto ids = ids_or_selection(a);
        if (ids.empty()) return err("바꿀 노드가 없음 (고른 것도 없음)");
        const std::string comp = a.str("component");
        const std::string key = a.str("key");
        auto type = E.component_types_.find(comp);
        // 먼저 모두 검사하고 나서 바꾼다(반만 바뀌지 않게)
        std::vector<std::pair<NodeId, Json>> next;
        for (NodeId id : ids) {
          const Node* n = sc.get(id);
          Json cur = n->components[comp].is_obj() ? n->components[comp]
                     : type != E.component_types_.end() ? schema_defaults(type->second.schema)
                                                        : Json::object();
          if (!key.empty()) cur.set(key, a["value"]);
          else if (a["value"].is_obj())
            for (auto& [k, v] : a["value"].obj()) cur.set(k, v);
          else return err("key가 없으면 value는 객체여야 함");
          if (type != E.component_types_.end())
            if (auto issues = check_schema(type->second.schema, cur); !issues.empty())
              return err(comp + "." + issues_text(issues));
          next.push_back({id, std::move(cur)});
        }
        for (auto& [id, v] : next) sc.set_component(id, comp, std::move(v));
        const std::string what = comp + (key.empty() ? "" : "." + key);
        E.set_label(ids.size() == 1 ? sc.get(ids[0])->name + "의 " + what + " 바꿈"
                                    : "노드 " + std::to_string(ids.size()) + "개의 " + what + " 바꿈");
        Json r = Json::object();
        r.set("ids", ids_json(ids));
        return ok(std::move(r));
      });

  def("component.add", "노드에 컴포넌트를 기본값으로 붙인다",
      R"J({"type":"object","title":"컴포넌트 붙이기","x-context":["node"],"additionalProperties":false,"required":["component"],
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},"component":{"type":"string","minLength":1}}})J",
      [this, &E](const Json& a) {
        auto ids = ids_or_selection(a);
        if (ids.empty()) return err("붙일 노드가 없음 (고른 것도 없음)");
        const std::string comp = a.str("component");
        auto type = E.component_types_.find(comp);
        if (type == E.component_types_.end()) return err("모르는 컴포넌트: " + comp + " (component.list로 찾음)");
        size_t added = 0;
        for (NodeId id : ids) {
          if (E.scene().get(id)->components.has(comp)) continue;
          E.scene().set_component(id, comp, schema_defaults(type->second.schema));
          ++added;
        }
        E.set_label(type->second.title + " 붙이기" + (ids.size() > 1 ? " (노드 " + std::to_string(ids.size()) + "개)" : ""));
        Json r = Json::object();
        r.set("added", double(added));
        return ok(std::move(r));
      });

  def("component.remove", "노드에서 컴포넌트를 뗀다",
      R"J({"type":"object","title":"컴포넌트 떼기","additionalProperties":false,"required":["component"],
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},"component":{"type":"string","minLength":1}}})J",
      [this, &E](const Json& a) {
        auto ids = ids_or_selection(a);
        if (ids.empty()) return err("뗄 노드가 없음 (고른 것도 없음)");
        const std::string comp = a.str("component");
        size_t removed = 0;
        for (NodeId id : ids) removed += E.scene().remove_component(id, comp) ? 1 : 0;
        if (!removed) return err("그 컴포넌트가 붙은 노드가 없음: " + comp);
        E.set_label(comp + " 떼기");
        Json r = Json::object();
        r.set("removed", double(removed));
        return ok(std::move(r));
      });

  def("component.list", "붙일 수 있는 컴포넌트 목록. query로 이름을 찾는다",
      R"J({"type":"object","title":"컴포넌트 찾기","x-readonly":true,"additionalProperties":false,
          "properties":{"query":{"type":"string","title":"찾을 말"}}})J",
      [&E](const Json& a) {
        const std::string q = a.str("query");
        std::vector<std::pair<int, const ComponentType*>> found;
        for (auto& [name, t] : E.component_types_) {
          const int s = std::max({match_score(name, q), match_score(t.title, q), match_score(t.description, q) / 2});
          if (s > 0) found.push_back({s, &t});
        }
        std::stable_sort(found.begin(), found.end(), [](auto& x, auto& y) { return x.first > y.first; });
        Json list = Json::array();
        for (auto& [s, t] : found) {
          Json j = Json::object();
          j.set("name", t->name);
          j.set("title", t->title);
          j.set("description", t->description);
          j.set("plugin", t->plugin);
          j.set("schema", t->schema);
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("components", std::move(list));
        return ok(std::move(r));
      });

  def("component.register", "새 컴포넌트 종류를 등록한다 (플러그인·스크립트용). schema는 type: object",
      R"J({"type":"object","title":"컴포넌트 등록","x-ui":"none","x-ui-why":"플러그인·스크립트가 컴포넌트 종류를 등록할 때 쓴다","x-history":false,"additionalProperties":false,"required":["name","schema"],
          "properties":{"name":{"type":"string","minLength":1,"maxLength":60},"title":{"type":"string"},
                        "description":{"type":"string"},"schema":{"type":"object"},"plugin":{"type":"string"}}})J",
      [&E](const Json& a) {
        if (a["schema"].str("type") != "object") return err("schema.type은 object여야 함");
        const std::string name = a.str("name");
        if (!E.add_component_type({name, a.str("title", name), a.str("description"), a["schema"], a.str("plugin", "script")}))
          return err("이미 있는 컴포넌트: " + name);
        return ok();
      });

  def("inspector.get", "고른 노드(또는 ids)의 컴포넌트와 값. 노드마다 다른 값은 mixed로 알린다. 스키마에 안 맞는 값은 issues에 이유",
      R"J({"type":"object","title":"인스펙터 값","x-readonly":true,"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        auto ids = ids_or_selection(a);
        Json r = Json::object();
        r.set("ids", ids_json(ids));
        r.set("count", double(ids.size()));
        if (ids.empty()) {
          r.set("components", Json::array());
          return ok(std::move(r));
        }
        // 이름
        bool same_name = true;
        for (NodeId id : ids) same_name = same_name && sc.get(id)->name == sc.get(ids[0])->name;
        if (same_name) r.set("name", sc.get(ids[0])->name);
        else r.set("name", Json::parse(R"J({"mixed":true})J"));
        // 모두 가진 컴포넌트 (첫 노드 순서대로)
        Json comps = Json::array();
        Json partial = Json::array();
        for (auto& [cname, cval] : sc.get(ids[0])->components.obj()) {
          bool all = true;
          for (NodeId id : ids) all = all && sc.get(id)->components.has(cname);
          if (!all) {
            partial.push(cname);
            continue;
          }
          auto type = E.component_types_.find(cname);
          Json c = Json::object();
          c.set("name", cname);
          c.set("title", type != E.component_types_.end() ? type->second.title : cname);
          Json fields = Json::array();
          // 스키마 칸 순서, 스키마가 없으면 값의 칸
          std::vector<std::string> keys;
          if (type != E.component_types_.end() && type->second.schema["properties"].is_obj())
            for (auto& [k, ps] : type->second.schema["properties"].obj()) keys.push_back(k);
          for (auto& [k, v] : cval.obj())
            if (std::find(keys.begin(), keys.end(), k) == keys.end()) keys.push_back(k);
          for (auto& k : keys) {
            Json f = Json::object();
            f.set("key", k);
            const Json* ps = nullptr;
            if (type != E.component_types_.end() && type->second.schema["properties"].has(k))
              ps = &type->second.schema["properties"][k];
            f.set("title", ps ? ps->str("title", k) : k);
            if (ps) f.set("schema", *ps);
            const Json& first = sc.get(ids[0])->components[cname][k];
            bool mixed = false;
            for (NodeId id : ids) mixed = mixed || !(sc.get(id)->components[cname][k] == first);
            if (mixed) {
              f.set("mixed", true);
              Json values = Json::array();
              for (NodeId id : ids) values.push(sc.get(id)->components[cname][k]);
              f.set("values", std::move(values));
            } else {
              f.set("value", first);
            }
            Json issues = Json::array();
            if (ps)
              for (NodeId id : ids) {
                const Json& v = sc.get(id)->components[cname][k];
                if (v.is_null()) continue;
                for (auto& i : check_schema(*ps, v)) {
                  Json one = Json::object();
                  one.set("id", double(id));
                  one.set("path", i.path);
                  one.set("reason", i.reason);
                  issues.push(std::move(one));
                }
              }
            if (issues.size()) f.set("issues", std::move(issues));
            fields.push(std::move(f));
          }
          c.set("fields", std::move(fields));
          comps.push(std::move(c));
        }
        r.set("components", std::move(comps));
        r.set("partial", std::move(partial));
        return ok(std::move(r));
      });

  def("inspector.check", "값을 넣기 전에 컴포넌트 스키마에 맞는지 본다. 안 맞으면 이유",
      R"J({"type":"object","title":"값 검사","x-readonly":true,"additionalProperties":false,"required":["component","key","value"],
          "properties":{"component":{"type":"string"},"key":{"type":"string"},"value":{}}})J",
      [&E](const Json& a) {
        auto type = E.component_types_.find(a.str("component"));
        if (type == E.component_types_.end()) return err("모르는 컴포넌트: " + a.str("component"));
        const Json& ps = type->second.schema["properties"][a.str("key")];
        Json r = Json::object();
        if (!ps.is_obj()) {
          r.set("ok", false);
          r.set("issues", Json::parse(R"J([{"path":"","reason":"알 수 없는 칸"}])J"));
          return ok(std::move(r));
        }
        auto issues = check_schema(ps, a["value"]);
        Json list = Json::array();
        for (auto& i : issues) {
          Json one = Json::object();
          one.set("path", i.path);
          one.set("reason", i.reason);
          list.push(std::move(one));
        }
        r.set("ok", issues.empty());
        r.set("issues", std::move(list));
        return ok(std::move(r));
      });

  // ---------------- 선택 ----------------
  def("selection.get", "고른 노드 id와 이름. city가 참이면 도시를 통째로 골랐다",
      R"J({"type":"object","title":"선택 보기","x-readonly":true,"additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json list = Json::array();
        for (NodeId id : E.selection_) {
          Json j = Json::object();
          j.set("id", double(id));
          j.set("name", E.scene().get(id)->name);
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("ids", ids_json(E.selection_));
        r.set("nodes", std::move(list));
        r.set("city", E.city_selected());
        return ok(std::move(r));
      });

  def("selection.set", "노드를 고른다. mode: replace(바꾸기), add(더하기), remove(빼기), toggle(뒤집기)",
      R"J({"type":"object","title":"고르기","x-history":false,"additionalProperties":false,"required":["ids"],
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "mode":{"type":"string","enum":["replace","add","remove","toggle"],"default":"replace"}}})J",
      [&E](const Json& a) {
        std::vector<NodeId> ids;
        for (auto& x : a["ids"].arr())
          if (E.scene().has(NodeId(x.as_num()))) ids.push_back(NodeId(x.as_num()));
        const std::string mode = a.str("mode", "replace");
        std::vector<NodeId> sel = mode == "replace" ? std::vector<NodeId>{} : E.selection_;
        for (NodeId id : ids) {
          auto it = std::find(sel.begin(), sel.end(), id);
          if (mode == "remove" || (mode == "toggle" && it != sel.end())) {
            if (it != sel.end()) sel.erase(it);
          } else if (it == sel.end()) {
            sel.push_back(id);
          }
        }
        E.set_selection(sel);
        Json r = Json::object();
        r.set("ids", ids_json(E.selection_));
        return ok(std::move(r));
      });

  def("selection.clear", "선택을 비운다",
      R"J({"type":"object","title":"선택 비우기","x-history":false,"additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        E.set_selection({});
        return ok();
      });

  // ---------------- 실행 취소·기록 ----------------
  auto history_result = [&E]() {
    Json r = Json::object();
    r.set("position", double(E.pos_));
    r.set("undo", E.pos_ ? Json(E.history_[E.pos_ - 1].label) : Json(nullptr));
    r.set("redo", E.pos_ < E.history_.size() ? Json(E.history_[E.pos_].label) : Json(nullptr));
    return r;
  };
  def("edit.undo", "마지막 기록 하나를 되돌린다. 에디터와 MCP가 같은 기록을 쓴다",
      R"J({"type":"object","title":"실행 취소","x-history":false,"x-group":"edit","additionalProperties":false,"properties":{}})J",
      [&E, history_result](const Json&) {
        if (E.pos_ == 0) return err("되돌릴 기록이 없음");
        const std::string label = E.history_[E.pos_ - 1].label;
        E.undo();
        Json r = history_result();
        r.set("undone", label);
        return ok(std::move(r));
      });
  def("edit.redo", "되돌린 기록 하나를 다시 한다",
      R"J({"type":"object","title":"다시 실행","x-history":false,"x-group":"edit","additionalProperties":false,"properties":{}})J",
      [&E, history_result](const Json&) {
        if (E.pos_ >= E.history_.size()) return err("다시 할 기록이 없음");
        const std::string label = E.history_[E.pos_].label;
        E.redo();
        Json r = history_result();
        r.set("redone", label);
        return ok(std::move(r));
      });
  def("edit.history", "실행 취소 기록 목록. position 앞까지가 적용된 기록. origin이 mcp면 AI가 한 것",
      R"J({"type":"object","title":"기록 보기","x-readonly":true,"x-group":"edit","additionalProperties":false,
          "properties":{"limit":{"type":"integer","minimum":1,"maximum":500,"default":100}}})J",
      [&E](const Json& a) {
        const size_t limit = size_t(a.num("limit", 100));
        const size_t start = E.history_.size() > limit ? E.history_.size() - limit : 0;
        Json list = Json::array();
        const double t = E.now();
        for (size_t i = start; i < E.history_.size(); ++i) {
          auto& h = E.history_[i];
          Json j = Json::object();
          j.set("index", double(i));
          j.set("label", h.label);
          j.set("command", h.command);
          j.set("origin", h.origin);
          j.set("seconds_ago", std::round(t - h.time));
          j.set("nodes", ids_json(h.nodes));
          j.set("applied", i < E.pos_);
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("position", double(E.pos_));
        r.set("entries", std::move(list));
        return ok(std::move(r));
      });
  def("edit.jump", "기록의 그 시점으로 간다: index번 기록까지 적용된 상태 (-1이면 맨 처음)",
      R"J({"type":"object","title":"기록 시점으로","x-history":false,"x-group":"edit","additionalProperties":false,"required":["index"],
          "properties":{"index":{"type":"integer","minimum":-1}}})J",
      [&E, history_result](const Json& a) {
        if (!E.jump(long(a.num("index", -1)))) return err("없는 기록 번호");
        return ok(history_result());
      });
  def("edit.group.begin", "끝날 때까지 한 명령들을 기록 하나로 묶는다 (끌기 한 번처럼)",
      R"J({"type":"object","title":"묶음 시작","x-history":false,"x-group":"edit","additionalProperties":false,"required":["label"],
          "properties":{"label":{"type":"string","minLength":1,"maxLength":120}}})J",
      [&E](const Json& a) {
        E.group_begin(a.str("label"), "editor");
        return ok();
      });
  def("edit.group.end", "묶음을 닫는다",
      R"J({"type":"object","title":"묶음 끝","x-history":false,"x-group":"edit","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        if (!E.in_group()) return err("열린 묶음이 없음");
        E.group_end();
        return ok();
      });
  def("edit.batch", "여러 명령을 차례로 부르고 기록 하나로 남긴다 (AI 요청 한 번을 한 번에 되돌릴 수 있게). 하나라도 실패하면 모두 되돌린다",
      R"J({"type":"object","title":"묶어 실행","x-ui":"none","x-ui-why":"AI·스크립트가 여러 명령을 한 기록으로 묶을 때 쓴다. 사람은 명령 찾기로 부른다","x-group":"edit","additionalProperties":false,"required":["calls"],
          "properties":{"label":{"type":"string","maxLength":120},
                        "calls":{"type":"array","minItems":1,"maxItems":1000,
                                 "items":{"type":"object","required":["command"],"additionalProperties":false,
                                          "properties":{"command":{"type":"string"},"args":{"type":"object"}}}}}})J",
      [&E](const Json& a) {
        Json results = Json::array();
        const std::string origin = E.txn_ ? E.txn_->origin : "editor";
        size_t i = 0;
        for (auto& c : a["calls"].arr()) {
          const std::string name = c.str("command");
          if (name == "edit.batch" || name == "edit.undo" || name == "edit.redo" || name == "edit.jump")
            return err("묶음 안에서 부를 수 없는 명령: " + name);
          // 묶음 자체가 MCP 규칙(켜짐·읽기 전용·확인)을 이미 지났다. 안의 명령은 다시 묻지 않되,
          // 사람만 부르는 명령은 MCP 묶음 안에서도 막는다.
          auto im = E.meta(name);
          if (origin == "mcp" && im && im->human_only) return err(name + ": 사람만 부를 수 있는 명령");
          CommandResult r = E.call(name, c["args"].is_obj() ? c["args"].stringify() : "{}",
                                   origin == "mcp" ? "mcp.batch" : origin);
          if (!r.ok) return err(std::to_string(i) + "번째 " + name + ": " + r.error);
          results.push(Json::valid(r.json) ? Json::parse(r.json) : Json(nullptr));
          ++i;
        }
        E.set_label(a.str("label", "명령 " + std::to_string(i) + "개 묶음"));
        Json r = Json::object();
        r.set("results", std::move(results));
        return ok(std::move(r));
      });

  // ---------------- 명령 팔레트·단축키·오른쪽 클릭 ----------------
  def("palette.search", "명령을 이름으로 찾는다 (명령 팔레트, Ctrl+K). 제목·명령 이름·설명에서 찾는다",
      R"J({"type":"object","title":"명령 찾기","x-readonly":true,"x-group":"ui","additionalProperties":false,
          "properties":{"query":{"type":"string","maxLength":200},"limit":{"type":"integer","minimum":1,"maximum":200,"default":30}}})J",
      [&E](const Json& a) {
        const std::string q = a.str("query");
        std::vector<std::pair<int, CommandMeta>> found;
        for (auto& m : E.commands()) {
          const int s = std::max({match_score(m.title, q) + 50, match_score(m.name, q), match_score(m.description, q) / 3});
          if (s > (q.empty() ? 0 : 50)) found.push_back({s, std::move(m)});
        }
        std::stable_sort(found.begin(), found.end(), [](auto& x, auto& y) {
          return x.first != y.first ? x.first > y.first : x.second.name < y.second.name;
        });
        Json list = Json::array();
        const size_t limit = size_t(a.num("limit", 30));
        for (auto& [s, m] : found) {
          if (list.size() >= limit) break;
          Json j = Json::object();
          j.set("name", m.name);
          j.set("title", m.title);
          j.set("description", m.description);
          Json keys = Json::array();
          for (auto& k : E.keys_for(m.name)) keys.push(k);
          j.set("keys", std::move(keys));
          j.set("readonly", m.readonly);
          j.set("needs_args", m.schema["required"].is_arr() && !m.schema["required"].arr().empty());
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("commands", std::move(list));
        return ok(std::move(r));
      });

  def("keymap.list", "모든 단축키(명령 → 키). 맥에서는 Ctrl이 Cmd",
      R"J({"type":"object","title":"단축키 보기","x-readonly":true,"x-group":"ui","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json list = Json::array();
        for (auto& [cmd, keys] : E.keymap()) {
          Json j = Json::object();
          j.set("command", cmd);
          auto m = E.meta(cmd);
          j.set("title", m ? m->title : cmd);
          Json k = Json::array();
          for (auto& x : keys) k.push(x);
          j.set("keys", std::move(k));
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("bindings", std::move(list));
        return ok(std::move(r));
      });

  def("keymap.set", "명령에 키를 지정한다(빈 배열이면 키를 뺀다). 다른 명령과 겹치면 conflicts에 알린다",
      R"J({"type":"object","title":"단축키 바꾸기","x-history":false,"x-group":"ui","additionalProperties":false,"required":["command","keys"],
          "properties":{"command":{"type":"string","minLength":1},
                        "keys":{"type":"array","items":{"type":"string","minLength":1},"maxItems":4}}})J",
      [&E](const Json& a) {
        const std::string cmd = a.str("command");
        Json keys = Json::array();
        for (auto& k : a["keys"].arr()) {
          const std::string n = Editor::normalize_key(k.as_str());
          if (n.empty()) return err("키 꼴이 아님: " + k.as_str() + " (예: Ctrl+Shift+D, F2, Delete)");
          keys.push(n);
        }
        Json conflicts = Json::array();
        for (auto& [other, okeys] : E.keymap()) {
          if (other == cmd) continue;
          for (auto& k : keys.arr())
            if (std::find(okeys.begin(), okeys.end(), k.as_str()) != okeys.end()) {
              Json c = Json::object();
              c.set("key", k.as_str());
              c.set("command", other);
              conflicts.push(std::move(c));
            }
        }
        Json km = E.settings_["keymap"].is_obj() ? E.settings_["keymap"] : Json::object();
        km.set(cmd, keys);
        E.settings_.set("keymap", std::move(km));
        E.save_settings();
        if (conflicts.size())
          E.notify("warn", "단축키가 겹침: " + conflicts.arr()[0].str("key") + " → " + conflicts.arr()[0].str("command"),
                   "keymap.set");
        Json r = Json::object();
        r.set("command", cmd);
        r.set("keys", std::move(keys));
        r.set("conflicts", std::move(conflicts));
        return ok(std::move(r));
      });

  def("keymap.reset", "단축키를 기본값으로 되돌린다. command가 없으면 모두",
      R"J({"type":"object","title":"단축키 기본값","x-history":false,"x-group":"ui","additionalProperties":false,
          "properties":{"command":{"type":"string"}}})J",
      [&E](const Json& a) {
        if (a.has("command")) {
          Json km = E.settings_["keymap"].is_obj() ? E.settings_["keymap"] : Json::object();
          km.erase(a.str("command"));
          E.settings_.set("keymap", std::move(km));
        } else {
          E.settings_.set("keymap", Json::object());
        }
        E.save_settings();
        return ok();
      });

  def("context.commands", "오른쪽 클릭 메뉴: 그 자리(고른 노드, 고른 도시 또는 빈 곳)에서 쓸 수 있는 명령. 고른 노드에 맞지 않는 명령(광원이 아닌데 광원 단위 등)은 뺀다",
      R"J({"type":"object","title":"오른쪽 클릭 메뉴","x-readonly":true,"x-group":"ui","additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E](const Json& a) {
        const std::vector<NodeId> ids = ids_or_selection(a);
        const bool on_node = !ids.empty();
        const char* where = on_node ? "node" : !a.has("ids") && E.city_selected() ? "city" : "scene";
        ContextNodes nodes(E.scene(), ids);
        Json list = Json::array();
        for (auto& m : E.commands()) {
          const auto in = [&m](std::string_view c) { return std::find(m.context.begin(), m.context.end(), c) != m.context.end(); };
          // 도시를 골랐으면 도시 명령에 빈 곳 명령(붙여넣기 등)도 같이
          const bool want = in(where) || (std::string_view(where) == "city" && in("scene"));
          if (!want || (on_node && !nodes.fits(m.schema["x-when"]))) continue;
          Json j = Json::object();
          j.set("name", m.name);
          j.set("title", m.title);
          Json keys = Json::array();
          for (auto& k : E.keys_for(m.name)) keys.push(k);
          j.set("keys", std::move(keys));
          j.set("needs_args", m.schema["required"].is_arr() && !m.schema["required"].arr().empty());
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("on", where);
        r.set("commands", std::move(list));
        return ok(std::move(r));
      });

  // ---------------- 상태·알림 ----------------
  def("status.get", "상태 막대 값: 선택 수, 노드·폴리곤 수, 셀, 프레임 시간, 저장 상태, 경고·오류 수, MCP",
      R"J({"type":"object","title":"상태 보기","x-readonly":true,"x-group":"ui","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) { return ok(E.status()); });

  def("log.list", "경고·오류·알림 목록 (최근 것이 뒤). node가 있으면 원인 오브젝트",
      R"J({"type":"object","title":"알림 목록","x-readonly":true,"x-group":"ui","additionalProperties":false,
          "properties":{"level":{"type":"string","enum":["info","warn","error"]},
                        "limit":{"type":"integer","minimum":1,"maximum":500,"default":100}}})J",
      [&E](const Json& a) {
        const std::string level = a.str("level");
        std::vector<const LogEntry*> picked;
        for (auto& e : E.log_)
          if (level.empty() || e.level == level) picked.push_back(&e);
        const size_t limit = size_t(a.num("limit", 100));
        const size_t start = picked.size() > limit ? picked.size() - limit : 0;
        Json list = Json::array();
        const double t = E.now();
        for (size_t i = start; i < picked.size(); ++i) {
          const LogEntry& e = *picked[i];
          Json j = Json::object();
          j.set("seq", double(e.seq));
          j.set("level", e.level);
          j.set("message", e.message);
          j.set("source", e.source);
          if (e.node) {
            j.set("node", double(e.node));
            j.set("scene", e.scene);
          }
          j.set("seconds_ago", std::round(t - e.time));
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("entries", std::move(list));
        return ok(std::move(r));
      });

  def("log.add", "알림을 남긴다 (플러그인·스크립트용). node를 주면 누를 때 그 오브젝트로 간다",
      R"J({"type":"object","title":"알림 남기기","x-ui":"none","x-ui-why":"플러그인·스크립트가 알림을 남길 때 쓴다","x-history":false,"x-group":"ui","additionalProperties":false,"required":["level","message"],
          "properties":{"level":{"type":"string","enum":["info","warn","error"]},
                        "message":{"type":"string","minLength":1,"maxLength":2000},
                        "node":{"type":"integer","minimum":1},"source":{"type":"string"}}})J",
      [&E](const Json& a) {
        E.notify(a.str("level"), a.str("message"), a.str("source", "script"), NodeId(a.num("node", 0)));
        return ok();
      });

  def("log.clear", "알림 목록을 비운다",
      R"J({"type":"object","title":"알림 비우기","x-history":false,"x-group":"ui","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        E.clear_log();
        return ok();
      });

  // ---------------- 플러그인 ----------------
  def("plugin.list", "설치된 플러그인: 이름, 버전, 켜짐, 의존, 등록한 명령",
      R"J({"type":"object","title":"플러그인 목록","x-readonly":true,"x-group":"plugin","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json r = Json::object();
        r.set("plugins", Json::parse(E.kernel_.plugins().status_json()));
        r.set("hot_reload",
#if defined(PRISM_HAS_DLOPEN)
              true
#else
              false
#endif
        );
        return ok(std::move(r));
      });

  def("plugin.enable", "플러그인을 켜거나 끈다. 끄면 그것에 기대는 플러그인도 함께 꺼진다",
      R"J({"type":"object","title":"플러그인 켜기·끄기","x-history":false,"x-group":"plugin","additionalProperties":false,"required":["name","enabled"],
          "properties":{"name":{"type":"string","minLength":1},"enabled":{"type":"boolean"}}})J",
      [&E](const Json& a) {
        std::string error;
        std::vector<std::string> off;
        if (!E.kernel_.plugins().set_enabled(a.str("name"), a.flag("enabled", true), &error, &off)) return err(error);
        Json r = Json::object();
        Json list = Json::array();
        for (auto& n : off) list.push(n);
        r.set("turned_off", std::move(list));
        E.notify("info", "플러그인 " + a.str("name") + (a.flag("enabled", true) ? " 켬" : " 끔"), "plugin.enable");
        return ok(std::move(r));
      });

  def("plugin.reload", "개발 중 플러그인을 다시 불러온다. 공유 라이브러리면 파일을 다시 연다. 상태는 플러그인이 state_put으로 넘긴 만큼 남는다",
      R"J({"type":"object","title":"플러그인 다시 불러오기","x-history":false,"x-group":"plugin","additionalProperties":false,"required":["name"],
          "properties":{"name":{"type":"string","minLength":1}}})J",
      [&E](const Json& a) {
        std::string error;
        if (!E.kernel_.plugins().reload(a.str("name"), &error)) return err(error);
        E.notify("info", "플러그인 다시 불러옴: " + a.str("name"), "plugin.reload");
        return ok();
      });

  def("plugin.scaffold", "plugins/_template를 복사해 새 C++ 플러그인 폴더(editor/, mcp/ 포함)를 만든다",
      R"J({"type":"object","title":"새 플러그인 만들기","x-history":false,"x-group":"plugin",
          "x-irreversible":"새 폴더와 파일을 디스크에 만든다(실행 취소로 지워지지 않음)",
          "additionalProperties":false,"required":["name"],
          "properties":{"name":{"type":"string","pattern":"^[a-z][a-z0-9]*(\\.[a-z][a-z0-9]*)+$","minLength":3,"maxLength":60,
                                "title":"플러그인 이름 (예: acme.trees)"},
                        "dir":{"type":"string","title":"만들 폴더 (없으면 틀 옆)"},
                        "confirm":{"type":"boolean"}}})J",
      [&E](const Json& a) {
        namespace fs = std::filesystem;
        const std::string name = a.str("name");
        for (size_t i = 0; i < name.size(); ++i) {
          const char c = name[i];
          const bool good = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.';
          if (!good || (c == '.' && (i == 0 || name[i - 1] == '.' || i + 1 == name.size())) || name.find('.') == std::string::npos)
            return err("이름은 'acme.trees'처럼 소문자·숫자와 점");
        }
        if (E.template_dir_.empty()) return err("플러그인 틀 위치를 모름 (이 빌드에는 틀이 없음)");
        std::error_code ec;
        const fs::path src(E.template_dir_);
        if (!fs::is_directory(src, ec)) return err("틀 폴더가 없음: " + E.template_dir_);
        const fs::path dst = a.has("dir") ? fs::path(a.str("dir")) : src.parent_path() / name;
        if (fs::exists(dst, ec)) return err("이미 있는 폴더: " + dst.string());
        std::string id = name;
        std::replace(id.begin(), id.end(), '.', '_');
        const std::string scope = name.substr(name.rfind('.') + 1);
        auto replace_all = [](std::string s, const std::string& from, const std::string& to) {
          for (size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + to.size())) s.replace(p, from.size(), to);
          return s;
        };
        auto rename_text = [&](std::string s) {
          s = replace_all(std::move(s), "prism.template", name);
          s = replace_all(std::move(s), "prism_template", id);
          s = replace_all(std::move(s), "template.", scope + ".");
          return s;
        };
        Json written = Json::array();
        fs::create_directories(dst, ec);
        if (ec) return err("폴더를 만들지 못함: " + dst.string());
        for (auto it = fs::recursive_directory_iterator(src, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
          if (ec) return err("틀을 읽지 못함");
          const fs::path rel = fs::relative(it->path(), src, ec);
          const fs::path out = dst / rename_text(rel.generic_string());
          if (it->is_directory()) {
            fs::create_directories(out, ec);
            continue;
          }
          std::ifstream in(it->path(), std::ios::binary);
          std::stringstream ss;
          ss << in.rdbuf();
          fs::create_directories(out.parent_path(), ec);
          std::ofstream o(out, std::ios::binary);
          o << rename_text(ss.str());
          if (!o) return err("파일을 쓰지 못함: " + out.string());
          written.push(out.lexically_relative(dst).generic_string());
        }
        E.notify("info", "새 플러그인 폴더: " + dst.string(), "plugin.scaffold");
        Json r = Json::object();
        r.set("dir", dst.string());
        r.set("files", std::move(written));
        return ok(std::move(r));
      });

  // ---------------- MCP ----------------
  def("mcp.status", "MCP 서버 상태: 켜짐, 읽기 전용, 사람 확인, 연결 방식(localhost 전용), 기다리는 요청 수",
      R"J({"type":"object","title":"MCP 상태","x-readonly":true,"x-group":"mcp","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json r = Json::object();
        r.set("enabled", E.mcp_.enabled);
        r.set("readonly", E.mcp_.readonly);
        r.set("approval", E.mcp_.approval);
        r.set("transport", E.mcp_.transport);
        r.set("localhost_only", true);
        r.set("client", E.mcp_.client);
        r.set("calls", double(E.mcp_.calls));
        r.set("pending", double(E.pending_.size()));
        return ok(std::move(r));
      });
  def("mcp.set", "MCP를 켜고 끄거나, AI를 읽기 전용으로 두거나, AI 명령을 사람이 확인한 뒤 적용하게 한다 (사람만)",
      R"J({"type":"object","title":"MCP 설정","x-history":false,"x-human-only":true,"x-group":"mcp","additionalProperties":false,
          "properties":{"enabled":{"type":"boolean","title":"켜기"},"readonly":{"type":"boolean","title":"읽기만"},
                        "approval":{"type":"boolean","title":"확인 뒤 적용"}}})J",
      [&E](const Json& a) {
        if (a.has("enabled")) E.mcp_.enabled = a.flag("enabled", true);
        if (a.has("readonly")) E.mcp_.readonly = a.flag("readonly", false);
        if (a.has("approval")) E.mcp_.approval = a.flag("approval", false);
        if (!E.mcp_.approval && !E.pending_.empty()) {
          // 확인 모드를 끄면 기다리던 요청은 거절한다 (모르게 적용되지 않게)
          while (!E.pending_.empty()) E.reject(E.pending_.front().id);
        }
        Json r = Json::object();
        r.set("enabled", E.mcp_.enabled);
        r.set("readonly", E.mcp_.readonly);
        r.set("approval", E.mcp_.approval);
        return ok(std::move(r));
      });
  def("mcp.pending", "사람의 확인을 기다리는 AI 요청",
      R"J({"type":"object","title":"기다리는 AI 요청","x-readonly":true,"x-group":"mcp","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json list = Json::array();
        const double t = E.now();
        for (auto& p : E.pending_) {
          Json j = Json::object();
          j.set("id", double(p.id));
          j.set("command", p.command);
          auto m = E.meta(p.command);
          j.set("title", m ? m->title : p.command);
          j.set("args", Json::valid(p.args) ? Json::parse(p.args) : Json(nullptr));
          j.set("seconds_ago", std::round(t - p.time));
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("pending", std::move(list));
        return ok(std::move(r));
      });
  def("mcp.approve", "기다리는 AI 요청을 적용한다 (사람만)",
      R"J({"type":"object","title":"AI 요청 적용","x-history":false,"x-human-only":true,"x-group":"mcp","additionalProperties":false,"required":["id"],
          "properties":{"id":{"type":"integer","minimum":1}}})J",
      [&E](const Json& a) {
        CommandResult r = E.approve(uint64_t(a.num("id", 0)));
        if (!r.ok) return err(r.error);
        return ok(Json::valid(r.json) ? Json::parse(r.json) : Json(nullptr));
      });
  def("mcp.reject", "기다리는 AI 요청을 버린다 (사람만)",
      R"J({"type":"object","title":"AI 요청 거절","x-history":false,"x-human-only":true,"x-group":"mcp","additionalProperties":false,"required":["id"],
          "properties":{"id":{"type":"integer","minimum":1}}})J",
      [&E](const Json& a) {
        if (!E.reject(uint64_t(a.num("id", 0)))) return err("기다리는 AI 요청이 아님");
        return ok();
      });
  def("mcp.activity", "AI가 최근에 바꾼 노드 (뷰포트에 표시하는 것)",
      R"J({"type":"object","title":"AI가 바꾼 노드","x-readonly":true,"x-group":"mcp","additionalProperties":false,
          "properties":{"seconds":{"type":"number","minimum":0,"maximum":3600,"default":10}}})J",
      [&E](const Json& a) {
        Json list = Json::array();
        for (auto& [id, ago] : E.ai_activity(a.num("seconds", 10))) {
          Json j = Json::object();
          j.set("id", double(id));
          j.set("name", E.scene().get(id)->name);
          j.set("seconds_ago", std::round(ago * 10) / 10);
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("nodes", std::move(list));
        return ok(std::move(r));
      });

  // ---------------- 도움말·설정 ----------------
  def("help.command", "명령 하나의 도움말: 제목, 설명, 단축키, 인자 표 (에디터 도움말과 MCP 도구 설명이 같은 글)",
      R"J({"type":"object","title":"명령 도움말","x-readonly":true,"x-group":"help","additionalProperties":false,"required":["name"],
          "properties":{"name":{"type":"string","minLength":1}}})J",
      [&E](const Json& a) {
        auto m = E.meta(a.str("name"));
        if (!m) return err("없는 명령: " + a.str("name"));
        Json r = Json::object();
        r.set("name", m->name);
        r.set("tool", Commands::tool_name(m->name));
        r.set("title", m->title);
        r.set("description", m->description);
        Json keys = Json::array();
        for (auto& k : E.keys_for(m->name)) keys.push(k);
        r.set("keys", std::move(keys));
        r.set("readonly", m->readonly);
        r.set("irreversible", m->irreversible);
        r.set("human_only", m->human_only);
        r.set("schema", m->schema);
        r.set("markdown", command_help_markdown(E, *m));
        return ok(std::move(r));
      });
  def("help.docs", "모든 명령의 문서(마크다운). plugin을 주면 그 플러그인 것만, groups를 주면 그 묶음(scene, file 등)만 (패널의 ? 단추)",
      R"J({"type":"object","title":"명령 문서","x-readonly":true,"x-group":"help","additionalProperties":false,
          "properties":{"plugin":{"type":"string"},
                        "groups":{"type":"array","items":{"type":"string","minLength":1},"maxItems":32}}})J",
      [&E](const Json& a) {
        std::vector<std::string> groups;
        if (a["groups"].is_arr())
          for (auto& g : a["groups"].arr()) groups.push_back(g.as_str());
        Json r = Json::object();
        r.set("markdown", commands_markdown(E, a.str("plugin"), groups));
        return ok(std::move(r));
      });
  def("settings.get", "에디터 설정: 단위, 자동 저장 간격, 카메라 속도, 툴팁, 화면 배율, 스냅, 기즈모, 고르기, 보기 방식, 단축키",
      R"J({"type":"object","title":"설정 보기","x-readonly":true,"x-group":"settings","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json r = Json::object();
        r.set("settings", E.settings_);
        r.set("schema", Editor::settings_schema());
        return ok(std::move(r));
      });
  // settings.set 인자 스키마는 설정 스키마에서 만든다 (단축키는 keymap.* 명령으로, 기본값은 빼서 준 칸만 바뀌게)
  static const std::string settings_set_schema = [] {
    Json props = Json::object();
    for (auto& [k, v] : Editor::settings_schema()["properties"].obj()) {
      if (k == "keymap") continue;
      Json p = Json::object();
      for (auto& [pk, pv] : v.obj())
        if (pk != "default") p.set(pk, pv);
      props.set(k, std::move(p));
    }
    Json sch = Json::object();
    sch.set("type", "object");
    sch.set("title", "설정 바꾸기");
    sch.set("x-history", false);
    sch.set("x-group", "settings");
    sch.set("additionalProperties", false);
    sch.set("properties", std::move(props));
    return sch.stringify();
  }();
  def("settings.set", "에디터 설정을 바꾼다 (준 칸만). 파일이 있으면 저장한다", settings_set_schema.c_str(),
      [&E](const Json& a) {
        for (auto& [k, v] : a.obj()) E.settings_.set(k, v);
        std::string error;
        if (!E.save_settings(&error)) E.notify("warn", error, "settings.set");
        Json r = Json::object();
        r.set("settings", E.settings_);
        return ok(std::move(r));
      });
  register_transform_commands();
  register_file_commands();
  register_outliner_commands();
  register_asset_commands();
  register_mesh_commands();
  register_layout_commands();
  register_library_commands();
  register_perf_commands();
  register_city_commands();
  register_terrain_commands();
  register_paint_commands();
  register_world_commands();
  register_play_commands();
  register_game_commands();
  register_physics_commands();
  register_anim_commands();
  register_anim_graph_commands();
  register_morph_commands();
  register_audio_commands();
  register_socket_commands();
  register_nav_commands();
  register_render_commands();
  register_environment_commands();
  register_particle_commands();
  register_water_commands();
  register_fx_commands();
  register_material_commands();
  register_texlib_commands();
  register_light_commands();
}

// ---------------- 도움말 글 ----------------

std::string command_help_markdown(const Editor& editor, const CommandMeta& m) {
  std::string s = "### " + m.title + " (`" + m.name + "`)\n\n";
  std::string tags = "MCP 도구 `" + Commands::tool_name(m.name) + "`";
  auto keys = editor.keys_for(m.name);
  if (!keys.empty()) {
    tags += " · 단축키 ";
    for (size_t i = 0; i < keys.size(); ++i) tags += (i ? ", " : "") + std::string("`") + keys[i] + "`";
  }
  if (m.readonly) tags += " · 읽기 전용";
  if (!m.history && !m.readonly) tags += " · 기록에 안 남음";
  if (m.human_only) tags += " · 사람만";
  s += tags + "\n\n" + m.description + "\n\n";
  if (!m.irreversible.empty()) s += "> 되돌릴 수 없음: " + m.irreversible + ". `confirm: true`가 있어야 돈다.\n\n";
  const Json& props = m.schema["properties"];
  if (props.is_obj() && props.size()) {
    std::set<std::string> required;
    if (m.schema["required"].is_arr())
      for (auto& r : m.schema["required"].arr()) required.insert(r.as_str());
    s += "| 인자 | 형식 | 꼭 | 설명 |\n|---|---|---|---|\n";
    for (auto& [k, p] : props.obj()) {
      std::string type = p["type"].is_str() ? p["type"].as_str() : "아무 값";
      if (p["enum"].is_arr()) {
        type = "";
        for (auto& e : p["enum"].arr()) type += (type.empty() ? "" : " \\| ") + e.stringify();
      }
      if (p["minItems"].is_num() && p["minItems"] == p["maxItems"])
        type += " (" + std::to_string(int(p["minItems"].as_num())) + "개)";
      std::string desc = p.str("title");
      if (p.has("default")) desc += (desc.empty() ? "" : ", ") + std::string("기본 ") + p["default"].stringify();
      if (p["minimum"].is_num() || p["maximum"].is_num()) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%s%g~%g", desc.empty() ? "" : ", ", p.num("minimum", -INFINITY), p.num("maximum", INFINITY));
        desc += buf;
      }
      s += "| `" + k + "` | " + type + " | " + (required.count(k) ? "예" : "") + " | " + desc + " |\n";
    }
    s += "\n";
  }
  return s;
}

std::string commands_api_json(const Editor& editor) {
  auto all = editor.commands();
  std::sort(all.begin(), all.end(), [](const CommandMeta& a, const CommandMeta& b) { return a.name < b.name; });
  Json list = Json::array();
  for (const CommandMeta& m : all) {
    Json c = Json::object();
    c.set("name", m.name);
    c.set("tool", Commands::tool_name(m.name));
    c.set("title", m.title);
    c.set("description", m.description);
    c.set("group", m.group);
    c.set("plugin", m.plugin);
    c.set("readonly", m.readonly);
    c.set("history", m.history);
    c.set("human_only", m.human_only);
    if (!m.irreversible.empty()) c.set("irreversible", m.irreversible);
    c.set("schema", m.schema);
    list.push(std::move(c));
  }
  Json r = Json::object();
  r.set("format", 1.0);
  r.set("engine_api", double(PRISM_ENGINE_API_VERSION));
  r.set("commands", std::move(list));
  return r.canonical();
}

std::string commands_markdown(const Editor& editor, std::string_view plugin, const std::vector<std::string>& groups) {
  auto all = editor.commands();
  std::stable_sort(all.begin(), all.end(), [](const CommandMeta& a, const CommandMeta& b) {
    return a.group != b.group ? a.group < b.group : a.name < b.name;
  });
  std::string s = "# Prism Engine 명령\n\n에디터 메뉴·팔레트·인스펙터와 MCP 도구가 같은 명령을 부른다. "
                  "MCP 도구 이름은 명령 이름의 `.`을 `_`로 바꾼 것이다. 이 글은 `help.docs` 명령이 만든다.\n\n";
  std::string group;
  for (auto& m : all) {
    if (!plugin.empty() && m.plugin != plugin) continue;
    if (!groups.empty() && std::find(groups.begin(), groups.end(), m.group) == groups.end()) continue;
    if (m.group != group) {
      group = m.group;
      s += "## " + group + "\n\n";
    }
    s += command_help_markdown(editor, m);
  }
  return s;
}

}  // namespace prism::editor
