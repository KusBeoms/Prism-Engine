#pragma once
// 도시를 바뀐 자리만 다시 만든다. 결과는 통째 생성(build_city + preview_mesh + split_cells)과 바이트까지 같다.
//
// 땅·도로: 땅 점을 앞 결과와 견주어 바뀐 점을 지나는 도로만 다시 풀고, 달라진 토막과 교차로 둘레의 땅만 다시 깎는다.
// 배치: 구역의 한 단계(앞줄·뒷줄·채우기의 필지 / 건물), 도로 하나의 주차·소품, 교차로 하나의 소품, 구역 하나의 나무가
//   저마다 일감이다. 일감은 읽은 자리(도로·땅·장애물)를 적어 둔다. 차례대로 돌며 읽은 자리가 바뀐 일감만 다시 돌리고,
//   결과가 달라지면 그 자리를 바뀐 자리에 더해 뒤 일감에 알린다.
// 칸: 내용이 바뀔 수 있는 칸만 다시 만든다.
//
// 앞 결과를 제자리에서 고치므로 옛것과 새것을 함께 들지 않는다. 처음에도 같은 길로 만든다 (모든 일감이 새 일감).
#include <map>
#include <memory>

#include "prism/city/city_build.hpp"
#include "prism/city/preview_mesh.hpp"

namespace prism::city {

class PartialBuild {
 public:
  static constexpr double kCell = 64;  // 도로 띠 조각과 같은 칸 크기에서만 된다

  /** source·out·mesh·cells 는 이것보다 오래 살아야 한다 */
  PartialBuild(CitySource& source, CityBuildResult& out, PreviewMesh& mesh, std::map<CellKey, PreviewCell>& cells);
  ~PartialBuild();
  PartialBuild(const PartialBuild&) = delete;
  PartialBuild& operator=(const PartialBuild&) = delete;

  /** 이 원본을 이 길로 만들 수 있는가 (항만이 든 원본은 통째로 만든다) */
  static bool supports(const Json& city);
  /** 앞 결과에서 이어 만들 수 있는가. 땅 편집·칠하기·풀·도로만 바뀌었고 남은 도로의 차례가 같아야 한다 */
  bool can_continue(const Json& city) const;
  /** 검증된 원본으로 결과와 칸을 고친다. 거짓이면 결과를 쓸 수 없다: 통째로 다시 만들어야 한다 */
  bool update(const Json& city, CellDiff& diff);
  /** 생성이 거른 것 모두. 길 그래프를 만들어야 알 수 있어 물을 때 만든다 (result().rejected 에도 든다) */
  const std::vector<Rej>& rejects();
  /** 무거운 끝 산출물을 채운다: compiled 의 header terrain roads junctions graph rejected, rejected, place.graph */
  void complete();

  /** 마지막 update 에서 다시 돌린 일감 수와 모든 일감 수 */
  struct Work { int ran = 0, units = 0, cells = 0; };
  Work last_work() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> p_;
};

}  // namespace prism::city
