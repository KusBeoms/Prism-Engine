// C++ citygen 이 TS citygen 과 같은 compiled 를 내는지 fixtures/city.txt(gen_city.ts 가 만든 기준)와 비교한다.
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/city/build.hpp"
#include "prism/city/bytes.hpp"

#ifndef PRISM_CITY_FIXTURE
#error "PRISM_CITY_FIXTURE가 정의되어야 한다"
#endif

using namespace prism::city;

namespace {

struct Sample {
  std::string name, source;
  std::vector<std::pair<std::string, std::string>> hashes;
  std::map<std::string, double> stats;
};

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
      if (kind == "city") out.push_back({rest, {}, {}, {}});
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

void check_sample(const Sample& s) {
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
                                           {"compiledJsonBytes", st.compiledJsonBytes}, {"warnings", static_cast<double>(r.warnings.size())}};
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
