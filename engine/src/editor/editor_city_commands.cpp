// 도시 편집 명령 (C1-9). 씬마다 도시 원본(city.json 꼴) 하나를 두고, 명령이 그 원본을 고친다.
// 실행 취소는 x-undo의 city.get/city.put으로 원본을 통째로 앞뒤 바꾼다.
// 씬에 도시가 없으면 아무것도 보이지 않고, 도로·지형을 처음 만들면 평평한 빈 땅에서 시작한다.
//
// city.new           예시 도시 또는 빈 땅으로 새로
// city.remove        도시를 통째로 지운다 (땅까지)
// city.select        도시를 통째로 고른다
// city.info          요약: 도로·구역·건물·소품·교차로 수, 칸(셀) 몇 개가 바뀌었나, 생성 시간
// city.road.add      점을 찍어 도로 (단면에 따라 차선·인도가 저절로)            [254]
// city.road.point    도로 점 옮기기·끼우기·빼기
// city.road.profile  2차선·4차선·일방통행·골목 단면                           [256]
// city.road.info     도로 하나: 단면, 길이, 차선·보도 폭
// city.road.set    차로 수·폭·중앙 분리대·주차·보도·일방통행을 하나씩
// city.road.remove
// city.zone.paint    붓으로 구역 쓰임을 칠한다 (닿은 구역을 바꾸거나 새 구역)   [259]
// city.zone.rules    구역의 높이(층수)·쓰임·스타일·밀도 규칙                    [258]
// city.zone.remove
// city.block.parcels 도로로 둘러싼 블록을 필지로 나눈다                        [257]
// city.props.along   가로등·나무·표지판을 도로 등급 따라 간격 배치              [261]
// city.props.remove
// city.snap          도로 가장자리·차선 가운데·인도 위에 붙일 자리              [260]
// city.import        OSM·GeoJSON·Shapefile 가져오기                            [262]
// city.validate      검증 오류·거른 것·경고를 자리와 함께                       [263]
// city.building.*    생성된 건물을 손으로 옮기기·스타일·지우기 (원본 예외로 남아 다시 생성해도 지킨다) [265]
// city.edits.*       손으로 고친 것 목록·되돌리기
// 교차로 모양은 생성기가 도로가 만나는 곳에 저절로 만든다 [255]. 땅과 도로를 고치면 바뀐 자리만,
// 구역·필지·규칙을 바꾸면 통째로 다시 만들고, 화면에는 바뀐 칸만 다시 올린다 [264].
#include <algorithm>
#include <cmath>
#include <set>

#include "editor_impl.hpp"
#include "prism/city/city_model.hpp"
#include "prism/city/import.hpp"
#include "prism/city/roads.hpp"
#include "prism/city/validate.hpp"
#include "city_sample_json.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

double r2(double v) { return std::round(v * 100.0) / 100.0; }

Json pt(double x, double z) {
  Json p = Json::array();
  p.push(r2(x));
  p.push(r2(z));
  return p;
}

Json empty_city(double half) {
  Json c = Json::object();
  c.set("schemaVersion", 1);
  c.set("cityRevision", 0);
  c.set("generatorVersion", 1);
  c.set("seed", 1);
  Json b = Json::array();
  b.push(pt(-half, -half));
  b.push(pt(half, -half));
  b.push(pt(half, half));
  b.push(pt(-half, half));
  c.set("bounds", std::move(b));
  c.set("terrain", city::flat_terrain(-half, -half, half, half, 0));
  for (const char* k : {"roads", "nodes", "ramps", "zones", "parcels", "buildings", "anchors", "parking", "greenery", "props",
                        "exceptions"})
    c.set(k, Json::array());
  return c;
}

// 배열 키를 읽어 고칠 수 있게 (없으면 빈 배열)
Json& arr_of(Json& c, const char* key) {
  if (!c[key].is_arr()) c.set(key, Json::array());
  for (auto& [k, v] : c.obj())
    if (k == key) return v;
  return c;  // 닿지 않는다
}

Json* find_id(Json& list, std::string_view id) {
  if (!list.is_arr()) return nullptr;
  for (auto& o : list.arr())
    if (o.str("id") == id) return &o;
  return nullptr;
}

std::string fresh_id(const Json& c, const char* key, const char* prefix) {
  std::set<std::string> used;
  for (const auto& o : c[key].arr()) used.insert(o.str("id"));
  for (int i = 1;; ++i) {
    std::string id = prefix + std::to_string(i);
    if (!used.count(id)) return id;
  }
}

std::string first_errors(const std::vector<city::ValidationError>& e) {
  std::string s;
  for (std::size_t i = 0; i < e.size() && i < 3; ++i) s += (i ? "; " : "") + e[i].path + ": " + e[i].msg;
  return s;
}

bool read_pts(const Json& a, std::vector<city::P2>* out) {
  if (!a.is_arr()) return false;
  for (const auto& p : a.arr()) {
    if (!p.is_arr() || p.size() < 2 || !p[0].is_num() || !p[1].is_num()) return false;
    out->push_back({p[0].as_num(), p[1].as_num()});
  }
  return true;
}

Json issue_json(const city::CityIssue& is) {
  Json j = Json::object();
  j.set("level", is.level);
  j.set("where", is.where);
  j.set("code", is.code);
  j.set("msg", is.msg);
  if (is.has_pos) j.set("at", pt(is.x, is.z));
  return j;
}

Json building_json(const city::BuildingHit& b) {
  Json j = Json::object();
  j.set("id", b.id);
  j.set("x", r2(b.x));
  j.set("z", r2(b.z));
  j.set("w", r2(b.w));
  j.set("d", r2(b.d));
  j.set("rot", r2(b.rot));
  j.set("height", r2(b.y1 - b.y0));
  j.set("generated", b.generated);
  return j;
}

constexpr const char* kUndo = R"("x-undo":{"read":"city.get","write":"city.put"})";
const char* kUses = R"(["residential","commercial","office","industrial","civic","park","nature","farm","water"])";
const char* kStyles = R"(["house","shop","apartment","office","highrise","civic","barn","lodge","landmark"])";
// 도로 폭 칸: 명령의 이름, 도시 원본의 이름, 단면에서 읽는 곳, 스키마
struct LaneField {
  const char* key;
  const char* source;
  double city::RoadProfile::* value;
  const char* schema;
};
constexpr LaneField kLaneFields[] = {
    {"lanes", "lanes", &city::RoadProfile::lanes, R"J("type":"integer","minimum":1,"maximum":8,"title":"차로 수 (한쪽 방향, 일방통행이면 모두)")J"},
    {"lane_width", "laneW", &city::RoadProfile::laneW, R"J("type":"number","minimum":2,"maximum":6,"title":"차로 폭(m)")J"},
    {"median", "median", &city::RoadProfile::median, R"J("type":"number","minimum":0,"maximum":20,"title":"중앙 분리대 폭(m)")J"},
    {"parking_left", "parkL", &city::RoadProfile::parkL, R"J("type":"number","minimum":0,"maximum":6,"title":"왼쪽 주차 폭(m)")J"},
    {"parking_right", "parkR", &city::RoadProfile::parkR, R"J("type":"number","minimum":0,"maximum":6,"title":"오른쪽 주차 폭(m)")J"},
    {"sidewalk", "walk", &city::RoadProfile::walk, R"J("type":"number","minimum":0,"maximum":15,"title":"보도 폭(m)")J"},
    {"planting", "plant", &city::RoadProfile::plant, R"J("type":"number","minimum":0,"maximum":6,"title":"가로수 띠 폭(m)")J"},
    {"shoulder", "shoulder", &city::RoadProfile::shoulder, R"J("type":"number","minimum":0,"maximum":6,"title":"갓길 폭(m)")J"},
};
std::string lane_props() {
  std::string s;
  for (const LaneField& f : kLaneFields) s += std::string("\"") + f.key + "\":{" + f.schema + "},";
  return s + R"("one_way":{"type":"boolean","title":"일방통행"})";
}

double road_length(const Json& pts) {
  double sum = 0;
  for (std::size_t i = 1; i < pts.size(); ++i)
    sum += std::hypot(pts[i][0].as_num() - pts[i - 1][0].as_num(), pts[i][1].as_num() - pts[i - 1][1].as_num());
  return sum;
}

const char* kProfiles = R"(["2lane","4lane","oneway","alley","expressway","arterial1","arterial2","collector","local"])";

std::string schema(const char* title, const char* rest, bool undo = true) {
  std::string s = std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"city",)J";
  if (undo) s += std::string(kUndo) + ",";
  return s + R"J("additionalProperties":false,)J" + rest + "}";
}
std::string sub(std::string s, const char* key, const char* value) {
  const std::string k = std::string("@") + key + "@";
  for (std::size_t p = s.find(k); p != std::string::npos; p = s.find(k)) s.replace(p, k.size(), value);
  return s;
}

}  // namespace

const Json& Editor::city_sample() {
  static const Json j = Json::parse(kCitySampleJson);
  return j;
}

Json Editor::city_blank(double size) { return empty_city(size / 2); }

city::CityModel& Editor::city_model(std::string_view scene_name) {
  const std::string name = scene_name.empty() ? active_ : std::string(scene_name);
  auto& slot = impl_->city_models[name];
  if (!slot.model) slot.model = std::make_unique<city::CityModel>();
  Scene* sc = scene(name);
  const bool has = sc && sc->city().is_obj();
  const uint64_t key = has ? sc->city_revision() + 1 : 0;
  if (!slot.seen || slot.key != key) {
    slot.model->update(has ? sc->city() : Json(nullptr));
    slot.key = key;
    slot.seen = true;
  }
  return *slot.model;
}

void Editor::Impl::register_city_commands() {
  Editor& E = ed;

  // 지금 씬의 도시 원본 (없으면 빈 땅)
  auto current = [&E]() -> Json {
    const Json& c = E.scene().city();
    return c.is_obj() ? c : Editor::city_blank();
  };
  // 고친 원본을 검증하고 씬에 쓴다. 고치기 전에 맞던 원본을 깨뜨리면 쓰지 않는다.
  auto commit = [&E, current](Json next, const std::string& label, Json result = Json::object()) -> Out {
    if (E.previewing()) {  // 끄는 동안: 씬과 기록은 그대로, 화면만
      if (!E.city_model().live(next)) return err("도시 원본이 틀려서 미리 볼 수 없음");
      return ok(std::move(result));
    }
    const auto before = city::validate_city_source(current());
    const auto after = city::validate_city_source(next);
    if (before.ok && !after.ok) return err("도시 원본 검증 오류: " + first_errors(after.errors));
    E.scene().raw_set_city(std::move(next));
    E.set_label(label);
    const auto& m = E.city_model();
    result.set("changed_cells", double(m.last_diff().changed.size() + m.last_diff().removed.size()));
    result.set("cells", double(m.cells().size()));
    if (!m.ok()) result.set("error", m.error());
    return ok(std::move(result));
  };

  def("city.get", "지금 씬의 도시 원본 (되돌리기용 날것). 없으면 city는 null",
      R"J({"type":"object","title":"도시 원본 읽기","x-readonly":true,"x-group":"city","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json r = Json::object();
        r.set("scene", E.active_scene());
        r.set("city", E.scene().city());
        return ok(std::move(r));
      });
  def("city.put", "씬의 도시 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). city가 null이면 지운다",
      R"J({"type":"object","title":"도시 원본 쓰기","x-ui":"none","x-ui-why":"되돌리기 기록이 쓰는 날것 명령","x-history":false,"x-group":"city","additionalProperties":false,
          "required":["scene","city"],"properties":{"scene":{"type":"string"},"city":{}}})J",
      [&E](const Json& a) {
        Scene* sc = E.scene(a.str("scene"));
        if (!sc) return err("없는 씬: " + a.str("scene"));
        sc->raw_set_city(a["city"].is_obj() ? a["city"] : Json());
        return ok();
      });

  static const std::string new_schema = schema("새 도시",
      R"J("properties":{"from":{"type":"string","enum":["sample","empty"],"default":"empty","title":"시작"},
          "size":{"type":"number","minimum":100,"maximum":4000,"default":400,"title":"빈 땅 한 변(m)"}})J");
  def("city.new", "도시를 새로 시작한다: 예시 도시(sample) 또는 평평한 빈 땅(empty)", new_schema.c_str(),
      [commit](const Json& a) {
        if (a.str("from", "empty") == "sample") return commit(Editor::city_sample(), "도시: 예시 도시로");
        return commit(Editor::city_blank(a.num("size", 400)), "도시: 빈 땅");
      });

  def("city.remove", "씬의 도시를 통째로 지운다: 땅·도로·구역·건물·소품 모두 (되돌리기 가능). 노드는 그대로 남는다",
      R"J({"type":"object","title":"도시 지우기","x-context":["city"],"x-group":"city","x-undo":{"read":"city.get","write":"city.put"},"additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        if (!E.scene().city().is_obj()) return err("이 씬에는 도시가 없음");
        const double buildings = E.city_model().ok() ? double(E.city_model().result()->place.buildings) : 0;
        const double roads = double(E.scene().city()["roads"].size());
        E.scene().raw_set_city(Json());
        E.select_city(false);
        E.set_label("도시 지우기");
        Json r = Json::object();
        r.set("roads", roads);
        r.set("buildings", buildings);
        return ok(std::move(r));
      });
  def("city.select", "도시를 통째로 고르거나(on이 참) 푼다. 고르면 노드 고르기는 풀리고, 인자 없는 scene.delete(Delete 키)가 도시를 지운다",
      R"J({"type":"object","title":"도시 고르기","x-history":false,"x-group":"city","additionalProperties":false,
          "properties":{"on":{"type":"boolean","default":true,"title":"고르기"}}})J",
      [&E](const Json& a) {
        const bool on = a.flag("on", true);
        if (on && !E.scene().city().is_obj()) return err("이 씬에는 도시가 없음");
        E.select_city(on);
        Json r = Json::object();
        r.set("city", E.city_selected());
        return ok(std::move(r));
      });

  def("city.info", "도시 요약: 도로·구역·건물·소품·교차로 수, 마지막에 바뀐 칸 수, 생성 시간(ms)",
      R"J({"type":"object","title":"도시 요약","x-readonly":true,"x-group":"city","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        const auto& m = E.city_model();
        Json r = Json::object();
        r.set("own", E.scene().city().is_obj());  // 거짓이면 이 씬에 도시가 없다
        r.set("ok", m.ok() || m.empty());
        if (!m.error().empty()) r.set("error", m.error());
        const Json& s = m.source_json();
        r.set("roads", double(s["roads"].size()));
        r.set("zones", double(s["zones"].size()));
        r.set("parcels", double(s["parcels"].size()));
        r.set("edits", double(s["exceptions"].size()));
        if (const auto* res = m.result()) {
          r.set("buildings", double(res->place.buildings));
          r.set("props", double(res->place.props));
          r.set("junctions", res->base.stats.junctions);
          r.set("rejected", double(m.rejects().size()));
          r.set("warnings", double(res->base.warnings.size()));
          r.set("ms", r2(m.build_ms()));
        }
        r.set("cells", double(m.cells().size()));
        r.set("changed_cells", double(m.last_diff().changed.size() + m.last_diff().removed.size()));
        r.set("revision", double(m.revision()));
        return ok(std::move(r));
      });

  // ---------------- 도로 ----------------
  static const std::string road_add = sub(schema("도로 그리기",
      R"J("x-preview":true,"required":["pts"],"properties":{"pts":{"type":"array","minItems":2,"maxItems":400,"title":"점",
          "items":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2}},
          "profile":{"type":"string","enum":@P@,"default":"2lane","title":"단면 (2차선, 4차선, 일방통행, 골목, 고속도로, 간선 1, 간선 2, 집산, 국지)"},
          "curve":{"type":"string","enum":["line","catmull"],"default":"catmull","title":"곡선"},
          "snap":{"type":"boolean","default":true,"title":"끝점을 가까운 도로에 붙이기"}})J"), "P", kProfiles);
  def("city.road.add", "점을 찍어 도로를 그린다. 단면(2차선·4차선·일방통행·골목 등)에 따라 차선과 인도가 저절로 생기고, "
      "다른 도로와 만나면 교차로가 저절로 생긴다",
      road_add.c_str(), [&E, current, commit](const Json& a) {
        Json c = current();
        std::vector<city::P2> pts;
        if (!read_pts(a["pts"], &pts) || pts.size() < 2) return err("점이 둘 이상 있어야 한다");
        // 끝점이 다른 도로 가운데 선 근처면 그 위로 붙인다 (교차로가 생기게)
        if (a.flag("snap", true)) {
          const auto& m = E.city_model();
          for (std::size_t i : {std::size_t(0), pts.size() - 1}) {
            const auto h = m.snap(pts[i][0], pts[i][1], "center", 4);
            if (h.ok) pts[i] = {h.x, h.z};
          }
        }
        Json road = Json::object();
        const std::string id = fresh_id(c, "roads", "r");
        road.set("id", id);
        road.set("cls", "local");
        road.set("curve", pts.size() > 2 ? a.str("curve", "catmull") : std::string("line"));
        Json jp = Json::array();
        for (const auto& p : pts) jp.push(pt(p[0], p[1]));
        road.set("pts", std::move(jp));
        if (!city::road_profile_preset(a.str("profile", "2lane"), &road)) return err("모르는 단면: " + a.str("profile"));
        arr_of(c, "roads").push(std::move(road));
        Json r = Json::object();
        r.set("road", id);
        return commit(std::move(c), "도로 그리기: " + id, std::move(r));
      });

  static const std::string road_point = schema("도로 점 고치기",
      R"J("x-preview":true,"required":["road","index"],"properties":{"road":{"type":"string","title":"도로"},
          "index":{"type":"integer","minimum":0,"title":"몇 번째 점"},
          "op":{"type":"string","enum":["move","insert","remove"],"default":"move","title":"할 일"},
          "at":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2,"title":"자리"}})J");
  def("city.road.point", "도로 점을 옮기거나(move) 그 앞에 끼우거나(insert) 뺀다(remove)", road_point.c_str(),
      [current, commit](const Json& a) {
        Json c = current();
        Json* road = find_id(arr_of(c, "roads"), a.str("road"));
        if (!road) return err("없는 도로: " + a.str("road"));
        Json pts = (*road)["pts"];
        const auto i = static_cast<std::size_t>(a.num("index", 0));
        const std::string op = a.str("op", "move");
        if (op == "remove") {
          if (i >= pts.size()) return err("점 번호가 범위 밖");
          if (pts.size() <= 2) return err("도로에는 점이 둘 이상 있어야 한다");
          pts.arr().erase(pts.arr().begin() + static_cast<long>(i));
        } else {
          std::vector<city::P2> at;
          Json one = Json::array();
          one.push(a["at"]);
          if (!read_pts(one, &at) || at.empty()) return err("at [x, z]가 필요하다");
          if (op == "insert") {
            if (i > pts.size()) return err("점 번호가 범위 밖");
            pts.arr().insert(pts.arr().begin() + static_cast<long>(i), pt(at[0][0], at[0][1]));
          } else {
            if (i >= pts.size()) return err("점 번호가 범위 밖");
            pts.arr()[i] = pt(at[0][0], at[0][1]);
          }
        }
        road->set("pts", std::move(pts));
        return commit(std::move(c), "도로 점: " + a.str("road"));
      });

  static const std::string road_profile = sub(schema("도로 단면",
      R"J("required":["road","profile"],"properties":{"road":{"type":"string","title":"도로"},
          "profile":{"type":"string","enum":@P@,"title":"단면 (2차선, 4차선, 일방통행, 골목, 고속도로, 간선 1, 간선 2, 집산, 국지)"}})J"), "P", kProfiles);
  def("city.road.profile", "도로 단면을 바꾼다: 2차선, 4차선, 일방통행, 골목 또는 등급 이름", road_profile.c_str(),
      [current, commit](const Json& a) {
        Json c = current();
        Json* road = find_id(arr_of(c, "roads"), a.str("road"));
        if (!road) return err("없는 도로: " + a.str("road"));
        road->erase("lanes");
        road->erase("oneWay");
        if (!city::road_profile_preset(a.str("profile"), road)) return err("모르는 단면: " + a.str("profile"));
        return commit(std::move(c), "도로 단면: " + a.str("road") + " " + a.str("profile"));
      });

  static const std::string road_info = std::string(R"J({"type":"object","title":"도로 정보","x-readonly":true,"x-group":"city","additionalProperties":false,
      "required":["road"],"properties":{"road":{"type":"string","title":"도로"}},
      "x-result":{"type":"object","required":["road","profile","lanes"],"properties":{"road":{"type":"string","title":"도로"},
        "profile":{"type":"string","title":"단면"},"length":{"type":"number","title":"길이(m)","description":"점을 곧게 이은 길이"},
        "points":{"type":"integer","title":"점 수"},)J") + lane_props() + "}}}";
  def("city.road.info", "도로 하나의 단면 이름, 길이, 차로 수와 차로·중앙 분리대·주차·보도·가로수 띠·갓길 폭(단면 기본값과 손으로 바꾼 값을 합친 것)",
      road_info.c_str(), [current](const Json& a) {
        Json c = current();
        const Json* road = find_id(arr_of(c, "roads"), a.str("road"));
        if (!road) return err("없는 도로: " + a.str("road"));
        const city::RoadProfile base = city::road_class_defaults(road->str("cls", "local"));
        const Json& own = (*road)["lanes"];
        Json r = Json::object();
        r.set("road", a.str("road"));
        r.set("profile", city::road_profile_name(*road));
        r.set("length", r2(road_length((*road)["pts"])));
        r.set("points", double((*road)["pts"].size()));
        for (const LaneField& f : kLaneFields) r.set(f.key, own.is_obj() ? own.num(f.source, base.*f.value) : base.*f.value);
        r.set("one_way", road->flag("oneWay", false));
        return ok(std::move(r));
      });

  static const std::string road_lanes = schema("도로 차선",
      (R"J("x-panel":"도로 차선","required":["road"],"properties":{"road":{"type":"string","title":"도로"},)J" + lane_props() + "}").c_str());
  def("city.road.set", "도로의 차로 수와 폭들을 바꾼다 (준 칸만). 나머지는 단면(city.road.profile) 값 그대로고, 단면을 다시 고르면 모두 그 단면 값으로 돌아간다",
      road_lanes.c_str(), [current, commit](const Json& a) {
        Json c = current();
        Json* road = find_id(arr_of(c, "roads"), a.str("road"));
        if (!road) return err("없는 도로: " + a.str("road"));
        Json own = (*road)["lanes"].is_obj() ? (*road)["lanes"] : Json::object();
        bool lanes = false;
        for (const LaneField& f : kLaneFields)
          if (a[f.key].is_num()) {
            own.set(f.source, r2(a[f.key].as_num()));
            lanes = true;
          }
        if (!lanes && !a["one_way"].is_bool()) return err("바꿀 칸이 없다");
        if (lanes) road->set("lanes", std::move(own));
        if (a["one_way"].is_bool()) {
          if (a["one_way"].as_bool()) road->set("oneWay", true);
          else road->erase("oneWay");
        }
        return commit(std::move(c), "도로 차선: " + a.str("road"));
      });

  static const std::string road_remove = schema("도로 지우기",
      R"J("required":["road"],"properties":{"road":{"type":"string","title":"도로"}})J");
  def("city.road.remove", "도로와 그 도로에 붙은 필지·경사로를 지운다", road_remove.c_str(), [current, commit](const Json& a) {
    Json c = current();
    const std::string id = a.str("road");
    auto& roads = arr_of(c, "roads").arr();
    const auto before = roads.size();
    std::erase_if(roads, [&](const Json& r) { return r.str("id") == id; });
    if (roads.size() == before) return err("없는 도로: " + id);
    std::erase_if(arr_of(c, "parcels").arr(), [&](const Json& p) { return p.str("road") == id; });
    std::erase_if(arr_of(c, "ramps").arr(), [&](const Json& p) { return p.str("road") == id; });
    std::erase_if(arr_of(c, "parking").arr(), [&](const Json& p) { return p.str("road") == id; });
    for (auto& n : arr_of(c, "nodes").arr())
      if (n["roads"].is_arr()) {
        Json keep = Json::array();
        for (const auto& r : n["roads"].arr())
          if (!r.is_str() || r.as_str() != id) keep.push(r);
        n.set("roads", std::move(keep));
      }
    std::erase_if(arr_of(c, "nodes").arr(), [](const Json& n) { return n["roads"].is_arr() && n["roads"].size() == 0; });
    if (c["terrain"]["edits"].is_arr()) {
      Json t = c["terrain"];
      Json edits = Json::array();
      for (const auto& e : t["edits"].arr())
        if (e.str("roadId") != id) edits.push(e);
      t.set("edits", std::move(edits));
      c.set("terrain", std::move(t));
    }
    return commit(std::move(c), "도로 지우기: " + id);
  });

  // ---------------- 구역 ----------------
  static const std::string paint = sub(schema("구역 칠하기",
      R"J("required":["use","pts"],"properties":{"use":{"type":"string","enum":@U@,"title":"쓰임"},
          "pts":{"type":"array","minItems":1,"maxItems":2000,"title":"붓 지나간 점",
                 "items":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2}},
          "radius":{"type":"number","minimum":1,"maximum":200,"default":12,"title":"붓 반지름(m)"}})J"), "U", kUses);
  def("city.zone.paint", "붓으로 구역 쓰임(주거·상업·공원 등)을 칠한다. 붓이 지난 구역은 쓰임이 바뀌어 건물 성격이 달라지고, "
      "구역이 없는 곳이면 붓 자국을 감싸는 새 구역을 만든다",
      paint.c_str(), [current, commit](const Json& a) {
        Json c = current();
        std::vector<city::P2> pts;
        if (!read_pts(a["pts"], &pts) || pts.empty()) return err("붓 점이 필요하다");
        const std::string use = a.str("use");
        Json touched = Json::array();
        for (auto& z : arr_of(c, "zones").arr()) {
          std::vector<city::P2> poly;
          if (!read_pts(z["poly"], &poly)) continue;
          const bool hit = std::any_of(pts.begin(), pts.end(), [&](const city::P2& p) { return city::point_in_poly(poly, p[0], p[1]); });
          if (!hit) continue;
          z.set("use", use);
          z.erase("style");  // 쓰임이 스타일을 고르게
          touched.push(z.str("id"));
        }
        Json r = Json::object();
        if (touched.size() == 0) {
          const double rad = a.num("radius", 12);
          std::vector<city::P2> ring;
          for (const auto& p : pts)
            for (int k = 0; k < 8; ++k) {
              const double t = k * 3.14159265358979323846 / 4;
              ring.push_back({p[0] + rad * std::cos(t), p[1] + rad * std::sin(t)});
            }
          const auto hull = city::hull_of(ring);
          if (hull.size() < 3) return err("구역을 만들 수 없다");
          Json z = Json::object();
          const std::string id = fresh_id(c, "zones", "z");
          z.set("id", id);
          z.set("use", use);
          Json poly = Json::array();
          for (const auto& p : hull) poly.push(pt(p[0], p[1]));
          z.set("poly", std::move(poly));
          arr_of(c, "zones").push(std::move(z));
          r.set("created", id);
        }
        r.set("zones", std::move(touched));
        return commit(std::move(c), "구역 칠하기: " + use, std::move(r));
      });

  static const std::string rules = sub(sub(schema("구역 규칙",
      R"J("required":["zone"],"properties":{"zone":{"type":"string","title":"구역"},
          "use":{"type":"string","enum":@U@,"title":"쓰임"},
          "style":{"type":"string","enum":@S@,"title":"건물 스타일 (비우면 쓰임대로)"},
          "density":{"type":"number","minimum":0,"maximum":1,"title":"밀도"},
          "floors":{"type":"array","items":{"type":"integer","minimum":1,"maximum":60},"maxItems":2,"title":"층수 [최소, 최대] (빈 배열이면 지움)"},
          "clear_style":{"type":"boolean","default":false,"title":"스타일 지우기"}})J"), "U", kUses), "S", kStyles);
  def("city.zone.rules", "구역 규칙을 바꾼다: 높이(층수 범위)·쓰임·건물 스타일·밀도. 필지의 건물이 이 규칙으로 다시 채워진다",
      rules.c_str(), [current, commit](const Json& a) {
        Json c = current();
        Json* z = find_id(arr_of(c, "zones"), a.str("zone"));
        if (!z) return err("없는 구역: " + a.str("zone"));
        if (a["use"].is_str()) z->set("use", a["use"]);
        if (a["style"].is_str()) z->set("style", a["style"]);
        if (a.flag("clear_style", false)) z->erase("style");
        if (a["density"].is_num()) z->set("density", a["density"]);
        if (a["floors"].is_arr()) {
          if (a["floors"].size() == 0) z->erase("floors");
          else if (a["floors"].size() == 2) z->set("floors", a["floors"]);
          else return err("floors는 [최소, 최대]");
        }
        return commit(std::move(c), "구역 규칙: " + a.str("zone"));
      });

  static const std::string zone_remove = schema("구역 지우기",
      R"J("required":["zone"],"properties":{"zone":{"type":"string","title":"구역"}})J");
  def("city.zone.remove", "구역을 지운다 (그 구역을 쓰던 필지는 구역을 비운다)", zone_remove.c_str(), [current, commit](const Json& a) {
    Json c = current();
    const std::string id = a.str("zone");
    auto& zones = arr_of(c, "zones").arr();
    const auto before = zones.size();
    std::erase_if(zones, [&](const Json& z) { return z.str("id") == id; });
    if (zones.size() == before) return err("없는 구역: " + id);
    for (auto& p : arr_of(c, "parcels").arr())
      if (p.str("zone") == id) p.erase("zone");
    std::erase_if(arr_of(c, "greenery").arr(), [&](const Json& g) { return g.str("zone") == id; });
    return commit(std::move(c), "구역 지우기: " + id);
  });

  // ---------------- 필지 ----------------
  static const std::string parcels = schema("블록을 필지로",
      R"J("required":["at"],"properties":{"at":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2,"title":"블록 안의 점"},
          "width":{"type":"number","minimum":6,"maximum":200,"default":20,"title":"필지 폭(m)"},
          "depth":{"type":"number","minimum":6,"maximum":200,"default":25,"title":"필지 깊이(m)"},
          "corner":{"type":"number","minimum":0,"maximum":60,"default":10,"title":"교차로에서 띄울 거리(m)"}})J");
  def("city.block.parcels", "점을 둘러싼 도로들의 앞면을 폭만큼 나눠 필지를 만든다. 필지에는 점이 든 구역을 붙인다",
      parcels.c_str(), [&E, current, commit](const Json& a) {
        const auto& m = E.city_model();
        if (!m.ok()) return err("도시가 만들어지지 않았다: " + m.error());
        const double x = a["at"][0].as_num(), z = a["at"][1].as_num();
        const double width = a.num("width", 20), depth = a.num("depth", 25), corner = a.num("corner", 10);
        Json c = current();
        const std::string zone = m.zone_at(x, z);
        Json made = Json::array();
        int fronts = 0;
        for (const auto& f : m.frontages(x, z)) {
          if (fronts >= 4 || f.dist > 160) break;
          const city::RoadGeo* road = nullptr;
          for (const auto& r : m.result()->base.debug.roads)
            if (r.id == f.road) road = &r;
          if (!road) continue;
          const double s0 = std::max(0.0, f.s0 + corner), s1 = std::min(road->length, f.s1 - corner);
          if (s1 - s0 < width * 0.6) continue;
          ++fronts;
          const auto mid = city::point_at(*road, (s0 + s1) / 2);
          const auto e = city::side_edges(mid.sec.data(), f.right);
          const double room = std::max(6.0, (f.dist - e.e5) * 1.8);
          const double d = std::min(depth, room);
          const int n = std::max(1, static_cast<int>(std::floor((s1 - s0) / width)));
          const double w = (s1 - s0) / n;
          for (int i = 0; i < n; ++i) {
            Json p = Json::object();
            const std::string id = fresh_id(c, "parcels", "pc");
            p.set("id", id);
            p.set("road", road->id);
            p.set("side", f.right ? "right" : "left");
            p.set("t0", r2(s0 + w * i));
            p.set("t1", r2(s0 + w * (i + 1)));
            p.set("depth", r2(d));
            if (!zone.empty()) p.set("zone", zone);
            arr_of(c, "parcels").push(std::move(p));
            made.push(id);
          }
        }
        if (made.size() == 0) return err("둘러싼 도로 앞면을 찾지 못했다 (블록 안을 눌러 주세요)");
        Json r = Json::object();
        r.set("parcels", std::move(made));
        if (!zone.empty()) r.set("zone", zone);
        return commit(std::move(c), "필지 나누기", std::move(r));
      });

  // ---------------- 소품 ----------------
  static const std::string along = schema("도로 따라 소품",
      R"J("required":["kind","roadClass"],"properties":{
          "kind":{"type":"string","enum":["lamp","tree","sign","bench","bin","bollard"],"title":"종류"},
          "roadClass":{"type":"string","enum":["expressway","arterial1","arterial2","collector","local"],"title":"도로 등급"},
          "spacing":{"type":"number","minimum":2,"maximum":200,"default":25,"title":"간격(m)"},
          "side":{"type":"string","enum":["both","left","right","stagger","median"],"default":"both","title":"쪽"},
          "offset":{"type":"number","minimum":0,"maximum":50,"default":0.6,"title":"가장자리에서(m)"}})J");
  def("city.props.along", "가로등·나무·표지판 등을 도로 등급을 따라 간격 맞춰 늘어놓는다. 같은 종류·등급 규칙이 있으면 바꾼다",
      along.c_str(), [current, commit](const Json& a) {
        Json c = current();
        c.set("propsMode", "add");  // 기본 소품 규칙을 두고 더한다
        const std::string kind = a.str("kind"), cls = a.str("roadClass");
        const std::string id = "user." + kind + "." + cls;
        const double sp = a.num("spacing", 25);
        Json rule = Json::object();
        rule.set("id", id);
        rule.set("kind", kind);
        rule.set("roadClass", cls);
        rule.set("side", a.str("side", "both"));
        Json spacing = Json::object();
        spacing.set("min", r2(sp * 0.8));
        spacing.set("target", r2(sp));
        spacing.set("max", r2(sp * 1.3));
        rule.set("spacing", std::move(spacing));
        rule.set("offset", a.num("offset", 0.6));
        rule.set("clearance", 1.5);
        auto& list = arr_of(c, "props");
        if (Json* old = find_id(list, id)) *old = std::move(rule);
        else list.push(std::move(rule));
        Json r = Json::object();
        r.set("rule", id);
        return commit(std::move(c), "소품 늘어놓기: " + kind + " " + cls, std::move(r));
      });
  static const std::string props_remove = schema("소품 규칙 지우기",
      R"J("required":["rule"],"properties":{"rule":{"type":"string","title":"규칙 id"}})J");
  def("city.props.remove", "도로 따라 소품 규칙을 지운다", props_remove.c_str(), [current, commit](const Json& a) {
    Json c = current();
    auto& list = arr_of(c, "props").arr();
    const auto before = list.size();
    std::erase_if(list, [&](const Json& p) { return p.str("id") == a.str("rule"); });
    if (list.size() == before) return err("없는 규칙: " + a.str("rule"));
    return commit(std::move(c), "소품 규칙 지우기");
  });

  // ---------------- 붙이기·검증 ----------------
  def("city.snap", "도로 가장자리(edge)·차선 가운데(lane)·인도 위(walk)·가운데 선(center)·가장 가까운 곳(any)에 붙일 자리",
      R"J({"type":"object","title":"도로에 붙이기","x-readonly":true,"x-group":"city","additionalProperties":false,"required":["at"],
          "properties":{"at":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2,"title":"점"},
                        "mode":{"type":"string","enum":["any","edge","lane","walk","center"],"default":"any","title":"어디에"},
                        "radius":{"type":"number","minimum":0.5,"maximum":100,"default":12,"title":"찾을 거리(m)"}}})J",
      [&E](const Json& a) {
        const auto h = E.city_model().snap(a["at"][0].as_num(), a["at"][1].as_num(), a.str("mode", "any"), a.num("radius", 12));
        Json r = Json::object();
        r.set("ok", h.ok);
        if (h.ok) {
          r.set("x", r2(h.x));
          r.set("y", r2(h.y));
          r.set("z", r2(h.z));
          r.set("road", h.road);
          r.set("kind", h.kind);
          r.set("s", r2(h.s));
          r.set("offset", r2(h.offset));
        }
        return ok(std::move(r));
      });

  def("city.validate", "도시 원본 검증 오류, 생성이 거른 것, 경고를 자리(at)와 함께. level로 거를 수 있다",
      R"J({"type":"object","title":"도시 검사","x-readonly":true,"x-group":"city","additionalProperties":false,
          "properties":{"level":{"type":"string","enum":["all","error","reject","warning"],"default":"all","title":"종류"},
                        "limit":{"type":"integer","minimum":1,"maximum":2000,"default":500,"title":"최대 몇 개"}}})J",
      [&E](const Json& a) {
        const auto list = E.city_model().issues();
        const std::string level = a.str("level", "all");
        const auto limit = static_cast<std::size_t>(a.num("limit", 500));
        Json items = Json::array();
        int errors = 0, rejects = 0, warnings = 0;
        for (const auto& is : list) {
          errors += is.level == "error";
          rejects += is.level == "reject";
          warnings += is.level == "warning";
          if ((level == "all" || is.level == level) && items.size() < limit) items.push(issue_json(is));
        }
        Json r = Json::object();
        r.set("errors", errors);
        r.set("rejects", rejects);
        r.set("warnings", warnings);
        r.set("items", std::move(items));
        return ok(std::move(r));
      });

  // ---------------- 가져오기 ----------------
  static const std::string import = schema("지도 가져오기",
      R"J("required":["path"],"properties":{"path":{"type":"string","minLength":1,"title":"파일 (.osm .geojson .json .shp)","x-widget":"file"},
          "mode":{"type":"string","enum":["new","add"],"default":"new","title":"새 도시로 / 지금 도시에 더하기"},
          "roads":{"type":"boolean","default":true,"title":"도로"},
          "buildings":{"type":"boolean","default":true,"title":"건물"},
          "zones":{"type":"boolean","default":true,"title":"땅 쓰임(구역)"}})J");
  def("city.import", "OpenStreetMap(.osm), GeoJSON, Shapefile(.shp+.dbf)에서 실제 도로·건물·땅 쓰임을 가져온다. "
      "new는 가져온 곳 크기의 평평한 땅에 새 도시로, add는 지금 도시에 더한다(좌표는 지금 원점 기준)",
      import.c_str(), [current, commit](const Json& a) {
        city::GeoImportOptions o;
        o.roads = a.flag("roads", true);
        o.buildings = a.flag("buildings", true);
        o.zones = a.flag("zones", true);
        const bool add = a.str("mode", "new") == "add";
        Json c = add ? current() : Json();
        if (add) {
          // id가 겹치지 않게 앞머리를 바꾼다
          for (int i = 1;; ++i) {
            o.prefix = "imp" + std::to_string(i);
            const std::string probe = o.prefix + "-";
            bool used = false;
            for (const char* k : {"roads", "buildings", "zones"})
              for (const auto& x : c[k].arr()) used = used || x.str("id").rfind(probe, 0) == 0;
            if (!used) break;
          }
        }
        city::GeoImport g;
        std::string error;
        if (!city::import_geo_file(a.str("path"), o, &g, &error)) return err(error);
        if (g.roads.empty() && g.buildings.empty() && g.zones.empty()) return err("가져올 도로·건물·구역이 없다");
        if (!add) {
          const double margin = 30;
          const double half = std::max({std::abs(g.min_x), std::abs(g.max_x), std::abs(g.min_z), std::abs(g.max_z), 50.0}) + margin;
          c = empty_city(std::ceil(half / 5) * 5);
        }
        for (auto& x : g.roads) arr_of(c, "roads").push(std::move(x));
        for (auto& x : g.buildings) arr_of(c, "buildings").push(std::move(x));
        for (auto& x : g.zones) arr_of(c, "zones").push(std::move(x));
        Json r = Json::object();
        r.set("roads", double(c["roads"].size()));
        r.set("buildings", double(c["buildings"].size()));
        r.set("zones", double(c["zones"].size()));
        r.set("skipped", g.skipped);
        Json w = Json::array();
        for (const auto& s : g.warnings) w.push(s);
        r.set("warnings", std::move(w));
        if (g.geographic) {
          r.set("lat0", g.lat0);
          r.set("lon0", g.lon0);
        }
        return commit(std::move(c), "지도 가져오기", std::move(r));
      });

  // ---------------- 손으로 고치기 ----------------
  def("city.building.pick", "점에 있는 건물 (자동으로 생긴 것 포함)",
      R"J({"type":"object","title":"건물 고르기","x-readonly":true,"x-group":"city","additionalProperties":false,"required":["at"],
          "properties":{"at":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2,"title":"점"}}})J",
      [&E](const Json& a) {
        const auto b = E.city_model().building_at(a["at"][0].as_num(), a["at"][1].as_num());
        Json r = Json::object();
        r.set("found", b.has_value());
        if (b) r.set("building", building_json(*b));
        return ok(std::move(r));
      });

  def("city.building.info", "건물 하나의 자리·크기·스타일·층수 (자동으로 생긴 것 포함)",
      R"J({"type":"object","title":"건물 정보","x-readonly":true,"x-group":"city","additionalProperties":false,"required":["id"],
          "properties":{"id":{"type":"string","title":"건물"}},
          "x-result":{"type":"object","required":["id","style"],"properties":{"id":{"type":"string","title":"건물"},
            "x":{"type":"number","title":"X(m)"},"z":{"type":"number","title":"Z(m)"},"w":{"type":"number","title":"가로(m)"},"d":{"type":"number","title":"세로(m)"},
            "rot":{"type":"number","title":"방향(도)"},"height":{"type":"number","title":"높이(m)"},"generated":{"type":"boolean","title":"자동으로 생김"},
            "style":{"type":"string","title":"스타일"},"floors":{"type":"integer","title":"층수"}}}})J",
      [&E](const Json& a) {
        const auto b = E.city_model().building(a.str("id"));
        if (!b) return err("없는 건물: " + a.str("id"));
        Json r = building_json(*b);
        r.set("style", b->style);
        r.set("floors", b->floors);
        return ok(std::move(r));
      });

  // 생성된 건물이면 예외(fixed·style·noBuild)로 남기고, 원본 건물이면 원본을 고친다
  static const std::string bmove = schema("건물 옮기기",
      R"J("required":["id","x","z"],"properties":{"id":{"type":"string","title":"건물"},
          "x":{"type":"number","minimum":-20000,"maximum":20000},"z":{"type":"number","minimum":-20000,"maximum":20000},
          "rot":{"type":"number","minimum":-360,"maximum":360,"title":"방향(도)"}})J");
  def("city.building.move", "건물을 옮긴다. 자동으로 생긴 건물은 손으로 고친 것으로 남아 다시 생성해도 그 자리를 지킨다",
      bmove.c_str(), [&E, current, commit](const Json& a) {
        Json c = current();
        const std::string id = a.str("id");
        if (Json* b = find_id(arr_of(c, "buildings"), id)) {
          b->set("x", r2(a.num("x", 0)));
          b->set("z", r2(a.num("z", 0)));
          if (a["rot"].is_num()) b->set("rot", r2(a["rot"].as_num()));
          return commit(std::move(c), "건물 옮기기: " + id);
        }
        if (!E.city_model().building(id)) return err("없는 건물: " + id);
        auto& ex = arr_of(c, "exceptions");
        Json* e = nullptr;
        for (auto& x : ex.arr())
          if (x.str("kind") == "fixed" && x.str("target") == id) e = &x;
        if (!e) {
          Json n = Json::object();
          n.set("kind", "fixed");
          n.set("id", fresh_id(c, "exceptions", "hand-fx"));
          n.set("target", id);
          e = &ex.push(std::move(n));
        }
        e->set("x", r2(a.num("x", 0)));
        e->set("z", r2(a.num("z", 0)));
        if (a["rot"].is_num()) e->set("rot", r2(a["rot"].as_num()));
        return commit(std::move(c), "건물 옮기기: " + id);
      });

  static const std::string bstyle = sub(schema("건물 스타일",
      R"J("required":["id","style"],"properties":{"id":{"type":"string","title":"건물"},"style":{"type":"string","enum":@S@,"title":"스타일 (주택, 가게, 아파트, 사무실, 고층, 공공, 헛간, 산장, 랜드마크)"}})J"),
      "S", kStyles);
  def("city.building.style", "건물 스타일을 바꾼다. 자동으로 생긴 건물은 다시 생성해도 지킨다", bstyle.c_str(),
      [&E, current, commit](const Json& a) {
        Json c = current();
        const std::string id = a.str("id");
        if (Json* b = find_id(arr_of(c, "buildings"), id)) {
          b->set("style", a.str("style"));
          return commit(std::move(c), "건물 스타일: " + id);
        }
        if (!E.city_model().building(id)) return err("없는 건물: " + id);
        auto& ex = arr_of(c, "exceptions");
        Json* e = nullptr;
        for (auto& x : ex.arr())
          if (x.str("kind") == "style" && x.str("target") == id) e = &x;
        if (!e) {
          Json n = Json::object();
          n.set("kind", "style");
          n.set("id", fresh_id(c, "exceptions", "hand-st"));
          n.set("target", id);
          e = &ex.push(std::move(n));
        }
        e->set("style", a.str("style"));
        return commit(std::move(c), "건물 스타일: " + id);
      });

  static const std::string bremove = schema("건물 지우기",
      R"J("required":["id"],"properties":{"id":{"type":"string","title":"건물"}})J");
  def("city.building.remove", "건물을 지운다. 자동으로 생긴 건물은 그 자리를 건축 금지로 남겨 다시 생성해도 비워 둔다",
      bremove.c_str(), [&E, current, commit](const Json& a) {
        Json c = current();
        const std::string id = a.str("id");
        auto& bs = arr_of(c, "buildings").arr();
        const auto before = bs.size();
        std::erase_if(bs, [&](const Json& b) { return b.str("id") == id; });
        if (bs.size() != before) {
          std::erase_if(arr_of(c, "exceptions").arr(), [&](const Json& e) { return e.str("target") == id; });
          return commit(std::move(c), "건물 지우기: " + id);
        }
        const auto b = E.city_model().building(id);
        if (!b) return err("없는 건물: " + id);
        const double rr = b->rot * 3.14159265358979323846 / 180;
        const double ax = std::cos(rr), az = -std::sin(rr), bx = std::sin(rr), bz = std::cos(rr);
        const double hw = b->w / 2 * 0.9, hd = b->d / 2 * 0.9;
        Json poly = Json::array();
        for (auto [u, v] : {std::pair{-1.0, -1.0}, {1.0, -1.0}, {1.0, 1.0}, {-1.0, 1.0}})
          poly.push(pt(b->x + ax * hw * u + bx * hd * v, b->z + az * hw * u + bz * hd * v));
        Json e = Json::object();
        e.set("kind", "noBuild");
        e.set("id", fresh_id(c, "exceptions", "hand-nb"));
        e.set("poly", std::move(poly));
        e.set("reason", "손으로 지움 " + id);
        e.set("target", id);
        arr_of(c, "exceptions").push(std::move(e));
        return commit(std::move(c), "건물 지우기: " + id);
      });

  def("city.edits.list", "손으로 고친 것(건물 옮김·스타일·지움, 건축 금지) 목록과 다시 생성한 뒤에도 지켜졌는지",
      R"J({"type":"object","title":"손으로 고친 것","x-readonly":true,"x-group":"city","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        const auto& m = E.city_model();
        Json items = Json::array();
        int kept = 0, lost = 0;
        static const Json kNone = Json::array();
        const Json& made = m.source_json()["exceptions"];
        for (const auto& e : (made.is_arr() ? made : kNone).arr()) {
          Json j = Json::object();
          const std::string kind = e.str("kind");
          j.set("id", e.str("id"));
          j.set("kind", kind);
          if (e.has("target")) j.set("target", e.str("target"));
          bool held = true;
          if (kind == "fixed") {
            const auto b = m.building(e.str("target"));
            held = b && std::abs(b->x - e.num("x", 0)) < 0.5 && std::abs(b->z - e.num("z", 0)) < 0.5;
          } else if (kind == "style") {
            held = false;
            if (const auto* res = m.result())
              for (const auto& b : res->base.compiled["buildings"].arr())
                if (b.str("id") == e.str("target")) held = b.str("style") == e.str("style");
          } else if (kind == "noBuild") {
            const auto& p = e["poly"];
            double cx = 0, cz = 0;
            for (const auto& q : p.arr()) {
              cx += q[0].as_num() / double(p.size());
              cz += q[1].as_num() / double(p.size());
            }
            if (p.size()) held = !m.building_at(cx, cz).has_value();
            j.set("at", pt(cx, cz));
          }
          if (kind != "noBuild" && e.has("x")) j.set("at", pt(e.num("x", 0), e.num("z", 0)));
          if (kind != "noBuild" && !e.has("x"))
            if (const auto b = m.building(e.str("target"))) j.set("at", pt(b->x, b->z));
          if (e.has("reason")) j.set("reason", e.str("reason"));
          j.set("held", held);
          (held ? kept : lost)++;
          items.push(std::move(j));
        }
        Json r = Json::object();
        r.set("kept", kept);
        r.set("lost", lost);
        r.set("items", std::move(items));
        return ok(std::move(r));
      });

  static const std::string revert = schema("손으로 고친 것 되돌리기",
      R"J("required":["id"],"properties":{"id":{"type":"string","title":"고친 것 id"}})J");
  def("city.edits.revert", "손으로 고친 것 하나를 빼서 생성 규칙대로 돌린다", revert.c_str(), [current, commit](const Json& a) {
    Json c = current();
    auto& ex = arr_of(c, "exceptions").arr();
    const auto before = ex.size();
    std::erase_if(ex, [&](const Json& e) { return e.str("id") == a.str("id"); });
    if (ex.size() == before) return err("없는 항목: " + a.str("id"));
    return commit(std::move(c), "손으로 고친 것 되돌리기: " + a.str("id"));
  });
}

}  // namespace prism::editor
