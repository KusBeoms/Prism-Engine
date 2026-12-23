// 공간 음향 살피기 (소리 개편 3단계): 본 스레드에서 씬의 메시 상자·도시 건물·땅에 광선을 쏴서
// 듣는 자리 둘레의 방 크기·벽 재질(잔향·초기 반사)과 소리에서 듣는 사람까지 사이 벽(투과 손실)을 구한다.
//  - 메시 노드는 월드 상자(축 정렬), 도시 건물은 돌린 상자, 땅은 높이 함수(없으면 y = 0 평면).
//  - 잔향: 광선 64개의 평균 거리로 부피·면적을 어림하고, 맞은 재질 흡음(안 맞은 광선은 열린 하늘 = 흡음 1)으로
//    아이링 식 RT60 = 0.161·V / (−S·ln(1 − ᾱ) + 4mV)를 세 대역마다 낸다.
//  - 초기 반사: 가까운 맞은 점 가운데 서로 40° 넘게 떨어진 것 6개까지, 크기는 √(1 − α)·(1 − 산란).
//  - 벽 너머: 선분이 지나는 상자마다 그 재질의 투과 손실(dB)을 더한다.
//  - 언덕 너머: 땅 높이 함수가 있으면 가장 높이 가리는 마루를 넘어 휘어 오는 만큼 줄인다 (높은 소리가 더 준다).
// 오디오 스레드는 건드리지 않는다. 결과는 Mixer::set_environment·set_occlusion으로 넘긴다.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "prism/city/city_model.hpp"
#include "prism/editor/audio.hpp"

namespace prism::editor::audio {

class Space {
 public:
  // 땅 높이 함수 (NaN이면 땅 없음). 비우면 y = 0 평면
  void rebuild(const Scene& scene, const std::vector<city::BuildingBox>& buildings, std::function<double(double, double)> ground,
               const std::string& ground_preset);
  Environment probe(const DVec3& at, int rays = 64) const;
  Bands3 occlusion(const DVec3& from, const DVec3& to) const;
  size_t boxes() const { return boxes_.size(); }
  struct Hit {
    double t = 0;
    DVec3 normal{0, 0, 0};
    int mat = -1;
  };
  // 광선이 처음 맞는 곳 (max_t 안). 맞으면 참
  bool cast(const DVec3& from, const DVec3& dir, double max_t, Hit* hit) const;

 private:
  struct Box {
    DVec3 lo, hi;    // 축 정렬 (건물은 돌리기 전 자리 기준)
    bool obb = false;
    double cx = 0, cz = 0;           // 건물: 가운데
    double c = 1, s = 0;             // 건물: y축 돌림의 cos·sin
    int mat = 0;
  };
  // 큰 도시는 건물이 수만 개라 광선마다 다 볼 수 없다. xz 격자 칸에 나눠 담고 선분이 지나는 칸만 본다.
  static constexpr double kCell = 32;   // 격자 한 칸 (m)
  static constexpr int kMaxSpan = 16;   // 한 변이 이 칸 수를 넘게 걸치는 상자는 격자에 넣지 않고 늘 본다
  void build_grid();
  // from에서 dir로 len까지 닿을 수 있는 상자 번호 (작은 것부터, 겹침 없이). 다음에 부를 때까지 쓸 수 있다
  const std::vector<uint32_t>& gather(const DVec3& from, const DVec3& dir, double len) const;
  static uint64_t cell_key(int64_t x, int64_t z) { return (uint64_t(uint32_t(x)) << 32) | uint64_t(uint32_t(z)); }
  std::unordered_map<uint64_t, std::vector<uint32_t>> grid_;
  std::vector<uint32_t> always_;
  double min_x_ = 0, min_z_ = 0, max_x_ = 0, max_z_ = 0;  // 격자에 든 상자를 감싸는 네모
  mutable std::vector<uint32_t> near_;  // 매번 새로 잡지 않게 다시 쓴다 (본 스레드에서만 부른다)
  std::vector<Box> boxes_;
  std::vector<acoustics::Acoustic> mats_;
  std::function<double(double, double)> ground_;
  int ground_mat_ = 0;
};

}  // namespace prism::editor::audio
