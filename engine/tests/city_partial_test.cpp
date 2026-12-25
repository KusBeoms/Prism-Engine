// 바뀐 자리만 다시 만든 도시가 통째로 만든 것과 바이트까지 같은지
#include <fstream>
#include <functional>

#include "city_partial_check.hpp"
#include "prism/city/city_model.hpp"
#include "check.hpp"

using namespace city_check;

namespace {
Json fixture_city(const std::string& name) {
  std::ifstream f(PRISM_CITY_FIXTURE);
  std::string line, at;
  while (std::getline(f, line)) {
    const auto sp = line.find(' ');
    const std::string k = line.substr(0, sp);
    if (k == "city" || k == "place") at = line.substr(sp + 1);
    if (k == "source" && at == name) return Json::parse(line.substr(sp + 1));
  }
  return {};
}
Json& sub(Json& o, const char* k) {
  for (auto& [n, v] : o.obj()) if (n == k) return v;
  return o.set(k, Json::array());
}
Json& edits(Json& c) { return Editor::at(sub(c, "terrain"), "edits"); }
Json& road(Json& c, const std::string& id) {
  for (auto& r : sub(c, "roads").arr()) if (r.str("id") == id) return r;
  static Json none;
  return none;
}
Json points(std::initializer_list<P2> l) {
  Json a = Json::array();
  for (const auto& p : l) {
    Json q = Json::array();
    q.push(p[0]), q.push(p[1]);
    a.push(std::move(q));
  }
  return a;
}
Json brush(const char* id, const char* mode, double r, double amount, std::initializer_list<P2> pts) {
  Json e = Json::object();
  e.set("kind", "brush"), e.set("id", id), e.set("mode", mode), e.set("r", r), e.set("strength", 1), e.set("amount", amount), e.set("pts", points(pts));
  return e;
}
Json new_road(const char* id, const char* cls, std::initializer_list<P2> pts) {
  Json r = Json::object();
  r.set("id", id), r.set("cls", cls), r.set("curve", "line"), r.set("pts", points(pts));
  return r;
}
void check_same(const std::string& what, const std::string& diff) {
  if (!diff.empty()) std::fprintf(stderr, "  %s: %s\n", what.c_str(), diff.c_str());
  CHECK(diff.empty());
}
/** 고친 판을 차례로 넣고, 되돌리고, 다시 하면서 판마다 통째 생성과 견준다 */
void walk(const std::string& city, const std::vector<std::pair<std::string, std::function<void(Json&)>>>& steps) {
  std::vector<std::pair<std::string, Json>> states{{"처음", fixture_city(city)}};
  for (const auto& [name, fn] : steps) {
    Json c = states.back().second;
    fn(c);
    const auto v = validate_city_source(c);
    if (!v.ok) std::fprintf(stderr, "  %s: %s %s\n", name.c_str(), v.errors[0].path.c_str(), v.errors[0].msg.c_str());
    CHECK(v.ok);
    states.emplace_back(name, std::move(c));
  }
  const std::size_t n = states.size();
  std::vector<std::size_t> order;
  for (std::size_t i = 0; i < n; ++i) order.push_back(i);
  for (std::size_t i = n - 1; i-- > 0;) order.push_back(i);  // 되돌리기
  for (std::size_t i = 1; i < n; ++i) order.push_back(i);    // 다시 하기
  std::vector<std::unique_ptr<Full>> full;
  for (const auto& s : states) full.push_back(build_full(s.second));
  Partial p;
  std::map<CellKey, PreviewCell> none;
  const std::map<CellKey, PreviewCell>* before = &none;
  for (std::size_t k = 0; k < order.size(); ++k) {
    const auto& [name, json] = states[order[k]];
    if (k) CHECK(p.build->can_continue(json));
    CHECK(p.build->update(json, p.diff));
    if (k) CHECK(p.build->last_work().ran < p.build->last_work().units);
    const std::string at = city + " " + std::to_string(k) + " " + name;
    check_same(at, compare(p, *full[order[k]]));
    check_same(at + " 바뀐 칸", compare_diff(p.diff, *before, full[order[k]]->cells));
    before = &full[order[k]]->cells;
  }
}
}  // namespace

TEST_CASE("부분 생성: 처음 만든 것이 통째 생성과 같다") {
  for (const char* name : {"a", "b", "c", "pa"}) {
    const Json c = fixture_city(name);
    Partial p;
    CHECK(p.build->update(c, p.diff));
    check_same(name, compare(p, *build_full(c)));
  }
  CHECK(!PartialBuild::supports(fixture_city("pb")));  // 항만은 통째로
}

TEST_CASE("부분 생성: 붓을 여러 자리에 (빈 땅, 칸 경계, 도로 위, 교차로, 건물, 땅 끝)") {
  walk("pa", {
      {"빈 땅", [](Json& c) { edits(c).push(brush("q1", "raise", 10, 2, {{-160, 160}})); }},
      {"칸 경계", [](Json& c) { edits(c).push(brush("q2", "raise", 6, 3, {{64, -64}, {64, -128}})); }},
      {"도로 위", [](Json& c) { edits(c).push(brush("q3", "lower", 12, 2, {{-108, -80}})); }},
      {"교차로", [](Json& c) { edits(c).push(brush("q4", "raise", 20, 1.5, {{3, 0}})); }},
      {"건물", [](Json& c) { edits(c).push(brush("q5", "raise", 15, 4, {{-50, -90}, {-40, 60}})); }},
      {"땅 끝", [](Json& c) { edits(c).push(brush("q6", "raise", 30, 2, {{199, 199}, {-199, -199}})); }},
      {"획이 길어짐", [](Json& c) { sub(edits(c).arr().back(), "pts").push(points({{-150, -190}})[0]); }},
      {"앞의 획을 지움", [](Json& c) { auto& e = edits(c).arr(); e.erase(e.end() - 4); }},
  });
}

TEST_CASE("부분 생성: 도로를 놓고 옮기고 지운다 (여러 칸, 교차로, 필지, 다리)") {
  walk("pa", {
      {"여러 칸을 지나는 도로", [](Json& c) { sub(c, "roads").push(new_road("n1", "local", {{-195, -35}, {195, -45}})); }},
      {"앞에 끼워 넣기", [](Json& c) { auto& r = sub(c, "roads").arr(); r.insert(r.begin(), new_road("n0", "collector", {{40, 20}, {40, 190}})); }},
      {"끝점 옮기기", [](Json& c) { sub(road(c, "n1"), "pts").arr()[1] = points({{150, 90}})[0]; }},
      {"필지를 지나게", [](Json& c) { sub(road(c, "n0"), "pts").arr()[1] = points({{100, 100}})[0]; }},
      {"등급", [](Json& c) { road(c, "C").set("cls", "collector"); }},
      {"다리 밑 땅", [](Json& c) { edits(c).push(brush("u", "lower", 25, 3, {{0, 140}})); }},
      {"회랑", [](Json& c) { Json e = Json::object(); e.set("kind", "corridor"), e.set("id", "k"), e.set("roadId", "n1"), e.set("cut", 1), e.set("fill", 4), e.set("shoulder", 2.5); edits(c).push(std::move(e)); }},
      {"지우기", [](Json& c) { auto& e = edits(c).arr(); e.pop_back(); auto& r = sub(c, "roads").arr(); std::erase_if(r, [](const Json& x) { return x.str("id") == "n1"; }); }},
  });
  walk("c", {
      {"램프 밑 땅", [](Json& c) { edits(c).push(brush("u", "raise", 18, 2, {{10, 0}})); }},
      {"간선 옮기기", [](Json& c) { sub(road(c, "x3"), "pts").arr()[1] = points({{-30, 95}})[0]; }},
  });
}

TEST_CASE("부분 생성: 칠하기와 풀·나무") {
  auto layer = [](Json& c, const char* list, const char* id, const char* key, const char* value, P2 at) {
    Json e = Json::object();
    e.set("id", id), e.set(key, value), e.set("pts", points({at})), e.set("r", 14), e.set("strength", 0.8);
    if (std::string(list) == "foliage") e.set("density", 0.5);
    Editor::at(sub(c, "terrain"), list).push(std::move(e));
  };
  walk("pa", {
      {"흙", [&](Json& c) { layer(c, "paint", "p", "layer", "dirt", {60, 64}); }},
      {"풀", [&](Json& c) { layer(c, "foliage", "f", "kind", "grass", {-60, 150}); }},
      {"나무", [&](Json& c) { layer(c, "foliage", "g", "kind", "tree", {128, -128}); }},
      {"풀 밑의 땅", [](Json& c) { edits(c).push(brush("u", "raise", 12, 3, {{-60, 150}})); }},
  });
}

TEST_CASE("부분 생성: 무작위로 고친 것을 이어 간다") {
  for (const char* name : {"a", "b", "c", "pa"})
    for (unsigned seed = 0; seed < 3; ++seed) {
      const Json city = fixture_city(name);
      Editor ed(seed, city);
      Partial p;
      std::vector<Json> history{city};
      std::map<CellKey, PreviewCell> before;
      Json now = city;
      for (int i = 0; i <= 10; ++i) {
        if (i) now = ed.pick(5) == 0 ? history[std::size_t(ed.pick(int(history.size())))] : ed.edit(now);
        history.push_back(now);
        CHECK(!i || p.build->can_continue(now));
        CHECK(p.build->update(now, p.diff));
        auto full = build_full(now);
        const std::string at = std::string(name) + " 씨앗 " + std::to_string(seed) + " 단계 " + std::to_string(i) + " " + ed.what;
        check_same(at, compare(p, *full));
        check_same(at, compare_diff(p.diff, before, full->cells));
        before = std::move(full->cells);
      }
    }
}

TEST_CASE("도시 모델: 붓을 누르는 동안 보이는 것이 확정한 것과 같고, 이어 만들 수 없는 편집도 결과가 같다") {
  const Json base = fixture_city("pa");
  CityModel m;
  CHECK(m.update(base));
  auto same = [&](const char* what, const Json& c) {
    const auto full = build_full(c);
    check_same(std::string(what) + " 칸 수", m.cells().size() == full->cells.size() ? "" : "다름");
    for (const auto& [k, cell] : full->cells) CHECK(m.cells().count(k) && m.cells().at(k).hash == cell.hash);
    CHECK_EQ(m.full_result()->base.compiled.stringify(), full->out.base.compiled.stringify());
    CHECK_EQ(m.rejects().size(), full->out.rejected.size());
  };
  same("처음", base);
  const auto rev = m.revision();
  Json next = base;
  for (int i = 1; i <= 4; ++i) {
    next = base;
    Json e = brush("live", "raise", 14, 2, {{-60, -90}});
    for (int k = 1; k < i; ++k) sub(e, "pts").push(points({{-60.0 + 8 * k, -90}})[0]);
    edits(next).push(std::move(e));
    CHECK(m.live(next));
    CHECK(m.is_live());
    same("미리보기", next);
  }
  CHECK_EQ(m.revision(), rev);
  CHECK(m.source_json() == base);
  // 틀린 원본은 보여 주지 않는다
  Json bad = next;
  edits(bad).arr().back().set("r", -1);
  CHECK(!m.live(bad));
  same("틀린 것 뒤", next);
  m.end_live();
  CHECK(!m.is_live());
  same("취소", base);
  // 미리 보던 것을 확정하면 다시 만들지 않지만, 바뀐 칸은 확정한 판끼리 견준 것이다
  CHECK(m.live(next));
  const auto before = build_full(base)->cells;
  CHECK(m.update(next));
  CHECK(!m.is_live());
  same("확정", next);
  check_same("확정 바뀐 칸", compare_diff(m.last_diff(), before, m.cells()));
  // 도로를 끄는 동안(가벼운 미리보기) 뒤에 붓, 확정
  Json moved = next;
  sub(road(moved, "C"), "pts").arr()[0] = points({{-90, -170}})[0];
  CHECK(m.live(moved));
  CHECK(m.is_live());
  CHECK(m.update(moved));
  same("도로 확정", moved);
  // 구역은 이어 만들지 못한다
  Json zone = moved;
  sub(zone, "zones").arr()[0].set("density", 0.4);
  const auto prev = m.cells();
  CHECK(m.update(zone));
  same("구역", zone);
  check_same("구역 바뀐 칸", compare_diff(m.last_diff(), prev, m.cells()));
  // 틀린 원본 → 비고, 되돌리면 돌아온다
  Json broken = zone;
  broken.set("bounds", Json());
  CHECK(m.update(broken));
  CHECK(!m.ok());
  CHECK(m.cells().empty());
  CHECK(m.update(zone));
  same("되돌리기", zone);
  // 항만은 통째로
  const Json port = fixture_city("pb");
  CHECK(m.update(port));
  same("항만", port);
}
