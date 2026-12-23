// C++ citygen 이 TS citygen 과 같은 compiled 를 내는지 fixtures/city.txt(gen_city.ts 가 만든 기준)와 비교한다.
#include <cstdio>
#include <fstream>
#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/city/build.hpp"
#include "prism/city/bytes.hpp"
#include "prism/city/city_build.hpp"
#include "prism/city/js.hpp"
#include "prism/city/port.hpp"
#include "prism/city/validate.hpp"

#ifndef PRISM_CITY_FIXTURE
#error "PRISM_CITY_FIXTURE가 정의되어야 한다"
#endif

using namespace prism::city;

namespace {

struct Sample {
  std::string name, source;
  bool place = false;
  std::vector<std::pair<std::string, std::string>> hashes;
  std::map<std::string, double> stats;
};

struct VCase {
  std::string name, source;
  bool ok = false;
  std::size_t count = 0;
  std::vector<std::string> errs;
};
/** sched-* 줄(항구 시간표)과 valid/vsource/verr 줄(검증 사례) */
std::vector<std::string>& sched_lines() { static std::vector<std::string> v; return v; }
std::vector<VCase>& vcases() { static std::vector<VCase> v; return v; }

const std::vector<Sample>& fixture() {
  static const std::vector<Sample> data = [] {
    std::vector<Sample> out;
    std::ifstream in(PRISM_CITY_FIXTURE);
    if (!in) std::fprintf(stderr, "fixture를 열 수 없다: %s\n", PRISM_CITY_FIXTURE);
    std::string line;
    while (std::getline(in, line)) {
      if (line.empty() || line[0] == '#') continue;
      const auto sp = line.find(' ');
      const std::string kind = line.substr(0, sp), rest = sp == std::string::npos ? "" : line.substr(sp + 1);
      if (kind.rfind("sched-", 0) == 0) { sched_lines().push_back(line); continue; }
      if (kind == "valid") {
        std::istringstream ss(rest);
        VCase v;
        std::string ok;
        ss >> v.name >> ok >> v.count;
        v.ok = ok == "true";
        vcases().push_back(v);
        continue;
      }
      if (kind == "vsource") { vcases().back().source = rest; continue; }
      if (kind == "verr") { vcases().back().errs.push_back(rest); continue; }
      if (kind == "sched") continue;
      if (kind == "city") out.push_back({rest, {}, false, {}, {}});
      else if (kind == "place") out.push_back({rest, {}, true, {}, {}});
      else if (out.empty()) continue;
      else if (kind == "source") out.back().source = rest;
      else if (kind == "hash" || kind == "stat") {
        const auto sp2 = rest.find(' ');
        const std::string k = rest.substr(0, sp2), v = rest.substr(sp2 + 1);
        if (kind == "hash") out.back().hashes.emplace_back(k, v);
        else out.back().stats[k] = std::stod(v);
      }
    }
    return out;
  }();
  return data;
}

std::string h(const Json& v) { return fnv_hex(v.canonical()); }

Json warnings_json(const std::vector<Rej>& w) { return rej_json(w); }

int compare(const Sample& s, const std::map<std::string, std::string>& got) {
  int bad = 0;
  for (const auto& [k, want] : s.hashes) {
    auto it = got.find(k);
    const std::string have = it == got.end() ? "(없음)" : it->second;
    if (have != want) {
      if (++bad <= 40) std::fprintf(stderr, "  [%s] %s: TS %s, C++ %s\n", s.name.c_str(), k.c_str(), want.c_str(), have.c_str());
    }
  }
  return bad;
}
void check_stats(const Sample& s, const std::map<std::string, double>& mine) {
  for (const auto& [k, want] : s.stats) {
    auto it = mine.find(k);
    if (it == mine.end() || it->second != want) {
      std::fprintf(stderr, "  [%s] stat %s: TS %g, C++ %g\n", s.name.c_str(), k.c_str(), want, it == mine.end() ? -1.0 : it->second);
      ::prism::test::fail(__FILE__, __LINE__, s.name + ": 통계 " + k);
    }
  }
}

void check_place(const Sample& s) {
  const Json src = Json::parse(s.source);
  const CitySource cs = read_source(src);
  const CityBuildResult r = build_city(cs);
  const Json& c = r.base.compiled;
  std::map<std::string, std::string> got;
  for (const char* k : {"terrain", "placements", "colliders", "graph", "parking", "buildings", "parcels", "rejected", "port"}) got[k] = h(c[k]);
  if (c["port"].is_obj())
    for (const char* k : {"decks", "access", "edges", "gateGap", "colliders", "controlled", "quayLength"}) got[std::string("port.") + k] = h(c["port"][k]);
  got["compiled"] = h(c);
  got["graph.nodes"] = h(c["graph"]["nodes"]);
  got["graph.edges"] = h(c["graph"]["edges"]);
  for (const auto& b : c["buildings"].arr()) got["building:" + b.str("id")] = h(b);
  for (const auto& p : c["parcels"].arr()) got["parcel:" + p.str("id")] = h(p);
  std::vector<std::pair<std::string, Json>> kinds, pk;
  auto bucket = [](std::vector<std::pair<std::string, Json>>& m, const std::string& k, const Json& v) {
    for (auto& [kk, vv] : m) if (kk == k) { vv.push(v); return; }
    m.push_back({k, Json::array()});
    m.back().second.push(v);
  };
  for (const auto& p : c["placements"].arr()) bucket(kinds, p.str("kind") == "tree" ? "tree:" + p.str("owner") : p.str("kind"), p);
  for (const auto& p : c["parking"].arr()) { const auto id = p.str("id"); bucket(pk, id.substr(0, id.find('-')), p); }
  for (const auto& [k, v] : kinds) got["placements:" + k] = h(v);
  for (const auto& [k, v] : pk) got["parking:" + k] = h(v);
  const int bad = compare(s, got);
  if (bad) ::prism::test::fail(__FILE__, __LINE__, s.name + ": 해시 " + std::to_string(bad) + "개가 다르다");
  const auto& ps = r.place;
  check_stats(s, {{"compiledJsonBytes", static_cast<double>(utf16_length(r.base.compiled.stringify()))}, {"buildings", ps.buildings}, {"lotsAccepted", ps.lotsAccepted}, {"lotsTried", ps.lotsTried},
                  {"props", ps.props}, {"treesZone", ps.treesZone}, {"treesEdge", ps.treesEdge}, {"graphNodes", ps.graph.nodes}, {"graphEdges", ps.graph.edges}});
}

void check_sample(const Sample& s) {
  if (s.place) { check_place(s); return; }
  const Json src = Json::parse(s.source);
  const CitySource cs = read_source(src);
  CHECK(source_hash(src).size() == 16);
  const BuildResult r = build_roads_and_terrain(cs);
  const Json& c = r.compiled;
  std::map<std::string, std::string> got;
  for (const char* k : {"header", "bounds", "terrain", "roads", "ribbons", "junctions", "rejected"}) got[k] = h(c[k]);
  got["compiled"] = h(c);
  got["warnings"] = h(warnings_json(r.warnings));
  for (std::size_t i = 0; i < c["roads"].size(); ++i) got["road:" + c["roads"][i].str("id")] = h(c["roads"][i]);
  for (std::size_t i = 0; i < c["ribbons"].size(); ++i) {
    const Json& ch = c["ribbons"][i];
    got["chunk:" + std::to_string(i) + ":" + ch["layer"].stringify() + ":" + ch.str("surface") + ":" + ch.str("key")] = h(ch);
  }
  for (std::size_t i = 0; i < c["junctions"].size(); ++i) got["junction:" + c["junctions"][i].str("id")] = h(c["junctions"][i]);
  int bad = 0;
  for (const auto& [k, want] : s.hashes) {
    auto it = got.find(k);
    const std::string have = it == got.end() ? "(없음)" : it->second;
    if (have != want) {
      if (++bad <= 40) std::fprintf(stderr, "  [%s] %s: TS %s, C++ %s\n", s.name.c_str(), k.c_str(), want.c_str(), have.c_str());
    }
  }
  if (bad) ::prism::test::fail(__FILE__, __LINE__, s.name + ": 해시 " + std::to_string(bad) + "개가 다르다");
  const auto& st = r.stats;
  const std::map<std::string, double> mine{{"roadsIn", st.roadsIn}, {"roadsOut", st.roadsOut}, {"roadsRejected", st.roadsRejected},
                                           {"roadLengthM", st.roadLengthM}, {"junctions", st.junctions}, {"ribbonChunks", st.ribbonChunks},
                                           {"ribbonVertices", st.ribbonVertices}, {"ribbonTriangles", st.ribbonTriangles},
                                           {"compiledJsonBytes", static_cast<double>(utf16_length(r.compiled.stringify()))}, {"warnings", static_cast<double>(r.warnings.size())}};
  for (const auto& [k, want] : s.stats) {
    auto it = mine.find(k);
    if (it == mine.end() || it->second != want) {
      std::fprintf(stderr, "  [%s] stat %s: TS %g, C++ %g\n", s.name.c_str(), k.c_str(), want, it == mine.end() ? -1.0 : it->second);
      ::prism::test::fail(__FILE__, __LINE__, s.name + ": 통계 " + k);
    }
  }
}

}  // namespace

TEST_CASE("city fixture loaded") { CHECK(fixture().size() >= 2); }

TEST_CASE("city roads+terrain match TS") {
  for (const auto& s : fixture()) check_sample(s);
}

TEST_CASE("city build is deterministic") {
  if (fixture().empty()) return;
  const Json src = Json::parse(fixture()[0].source);
  const CitySource cs = read_source(src);
  CHECK(h(build_roads_and_terrain(cs).compiled) == h(build_roads_and_terrain(cs).compiled));
}

namespace {
std::string b2s(bool b) { return b ? "true" : "false"; }
std::string ints(const std::vector<int>& v) {
  std::string s;
  for (std::size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + std::to_string(v[i]);
  return s;
}
std::string veh(const port::Veh& v) {
  return js::num(v.x) + " " + js::num(v.z) + " " + js::num(v.hdg) + " " + std::to_string(v.carry) + " " + b2s(v.moving);
}
}  // namespace

TEST_CASE("city port bake+schedule match TS") {
  const Sample* pb = nullptr;
  for (const auto& s : fixture()) if (s.name == "pb") pb = &s;
  CHECK(pb != nullptr);
  if (!pb) return;
  const Json src = Json::parse(pb->source);
  const Json& ps = src["facilities"]["port"];
  CHECK(ps.is_obj());
  port::PortModel m = port::build_model(ps);
  std::vector<std::string> mine;
  std::string h0;
  for (std::size_t i = 0; i < m.ships.size(); ++i) h0 += (i ? ";" : "") + ints(m.ships[i].h0);
  mine.push_back("sched-h0 " + h0);
  std::string ord;
  for (std::size_t i = 0; i < m.cranes.size(); ++i) ord += (i ? ";" : "") + ints(m.cranes[i].order);
  mine.push_back("sched-order " + ord);
  const auto span = port::docked_span(m, 0);
  mine.push_back("sched-span " + js::num(span[0]) + "," + js::num(span[1]));
  for (double t = 0; t < 960; t += 3.7) {
    const auto s = port::ship_state(m, 0, t);
    const auto f = port::crane_at_clock(m, 0, t);
    const std::string ts = js::num(t);
    mine.push_back("sched-ship " + ts + " " + s.phase + " " + js::num(s.x) + " " + js::num(s.z) + " " + js::num(s.heading) + " " + b2s(s.present) + " " + b2s(s.docked) + " " +
                   js::num(s.tWork) + " " + js::num(s.gang) + " " + std::to_string(s.cycles));
    mine.push_back("sched-crane " + ts + " " + b2s(f.active) + " " + js::num(f.sc) + " " + js::num(f.r) + " " + js::num(f.y) + " " + std::to_string(f.carry) + " " +
                   std::to_string(f.slot) + " " + b2s(f.slotHidden) + " " + ints(f.tops) + " " + std::to_string(f.swapId) + " " + veh(f.u) + " " + veh(f.l));
  }
  const auto& want = sched_lines();
  CHECK(want.size() == mine.size());
  int bad = 0;
  for (std::size_t i = 0; i < want.size() && i < mine.size(); ++i)
    if (want[i] != mine[i] && ++bad <= 5) std::fprintf(stderr, "  TS  %s\n  C++ %s\n", want[i].c_str(), mine[i].c_str());
  if (bad) ::prism::test::fail(__FILE__, __LINE__, "항구 시간표 " + std::to_string(bad) + "줄이 다르다");
}

TEST_CASE("city validation matches TS") {
  CHECK(vcases().size() >= 5);
  for (const auto& v : vcases()) {
    const auto r = validate_city_source(Json::parse(v.source));
    std::vector<std::string> mine;
    for (const auto& e : r.errors) mine.push_back(e.path + "|" + e.code + "|" + e.msg);
    if (r.ok != v.ok || r.errors.size() != v.count || mine != v.errs) {
      std::fprintf(stderr, "  [%s] TS %zu개, C++ %zu개\n", v.name.c_str(), v.count, mine.size());
      for (std::size_t i = 0; i < std::max(mine.size(), v.errs.size()); ++i) {
        const std::string a = i < v.errs.size() ? v.errs[i] : "-", b = i < mine.size() ? mine[i] : "-";
        if (a != b) std::fprintf(stderr, "    TS  %s\n    C++ %s\n", a.c_str(), b.c_str());
      }
      ::prism::test::fail(__FILE__, __LINE__, "검증 사례 " + v.name);
    }
  }
}

// 웹 빌드(Emscripten 기본값)는 예외를 잡지 못해 throw가 곧 중단이라 이 시험은 예외가 켜진 빌드에서만 돈다.
// 검증 결과 자체는 위의 "city validation matches TS"가 두 빌드 모두에서 본다.
#if !defined(__EMSCRIPTEN__)
TEST_CASE("city build rejects invalid source") {
  for (const auto& v : vcases()) {
    if (v.name != "many") continue;
    bool threw = false;
    try {
      (void)build_roads_and_terrain(read_source(Json::parse(v.source)));
    } catch (const BuildError& e) {
      threw = true;
      CHECK(e.errors.size() == v.count);
      CHECK(std::string(e.what()).rfind("원본 검증 실패: name type; seed type; bounds self-intersect", 0) == 0);
    } catch (const std::exception&) {
    }
    CHECK(threw);
  }
}
#endif
