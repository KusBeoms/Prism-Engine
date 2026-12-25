#pragma once
// 리본 메시 (city/gen/ribbon-mesh.ts + ribbons.ts 이식): 도로 조각·교차로를 표면별·청크별 메시로.
#include <array>
#include <map>
#include <set>
#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "prism/city/junctions.hpp"

namespace prism::city {
using V5 = std::array<double, 5>;
struct Orient {
  enum Kind { Up, Down, Side } kind = Up;
  double x = 0, z = 0;
  static Orient up() { return {Up, 0, 0}; }
  static Orient down() { return {Down, 0, 0}; }
  static Orient side(double x, double z) { return {Side, x, z}; }
};
struct MeshStats { double vertices, triangles; std::map<std::string, double> bySurface; bool overflow; };

class MeshSet {
 public:
  MeshSet(double chunk, bool withUv, double maxVertices) : chunk_(chunk), withUv_(withUv), maxVertices_(maxVertices) {}
  void tri(int layer, const char* surface, V5 a, V5 b, V5 c, Orient o);
  void quad(int layer, const char* surface, const V5& p0, const V5& p1, const V5& q0, const V5& q1, Orient o) {
    tri(layer, surface, p0, p1, q0, o);
    tri(layer, surface, p1, q1, q0, o);
  }
  /** 층·표면·칸 차례로 줄 세운 묶음 (빈 것은 뺀다). 다음 tri 까지만 쓴다 */
  struct View { int layer; const std::string& surface; double cx, cz; const std::vector<double>& pos; const std::vector<double>& idx; };
  std::vector<View> views() const;
  /** RibbonChunk 배열 */
  Json chunks() const;
  MeshStats stats() const;
  bool overflow = false;
  // 있으면 이 조각(chunk 칸)의 삼각형만 만든다
  const std::set<std::pair<int, int>>* only = nullptr;

 private:
  // 같은 꼭짓점인가: 자리는 1 cm, uv는 0.1까지 본다
  struct Key {
    std::array<std::int64_t, 5> v;
    char tag;
    bool operator==(const Key&) const = default;
  };
  struct KeyHash {
    std::size_t operator()(const Key& k) const {
      std::uint64_t h = static_cast<unsigned char>(k.tag);
      for (const auto x : k.v) h = (h ^ static_cast<std::uint64_t>(x)) * 0x9E3779B97F4A7C15ull, h ^= h >> 32;
      return static_cast<std::size_t>(h);
    }
  };
  struct Bucket {
    int layer;
    std::string surface;
    double cx, cz;
    std::vector<double> pos, uv, idx;
    std::unordered_map<Key, double, KeyHash> map;
  };
  Bucket& bucket(int layer, const char* surface, double cx, double cz);
  std::vector<const Bucket*> sorted() const;
  double push(Bucket& b, const V5& v, char tag);
  void emit(Bucket& b, const V5& a, const V5& c, const V5& d, char tag);
  double chunk_;
  bool withUv_;
  double maxVertices_;
  std::vector<Bucket> buckets_;
  std::map<std::tuple<int, std::string_view, double, double>, std::size_t> index_;  // 표면 이름은 늘 고정 문자열이다
  double nv_ = 0, nt_ = 0;
};

struct Piece { int ri; double sa, sb; bool capA, capB; };
std::vector<Piece> road_pieces(const std::vector<RoadGeo>& roads, const std::vector<const Cluster*>& clusters);
struct RibbonCtx { MeshSet& mesh; const Terrain& terrain; ThinTol tol; };
void emit_piece(RibbonCtx& ctx, const RoadGeo& r, const Piece& pc);
void emit_junction(RibbonCtx& ctx, const JunctionGeom& g);
}  // namespace prism::city
