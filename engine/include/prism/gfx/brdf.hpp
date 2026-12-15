// BRDF의 CPU 판 (gfx/brdf.ts 이식). shaders/pbr.wgsl의 식과 한 줄씩 같아야 한다.
//   스펙큘러 = D_GGX · V_SmithGGX(높이 상관) · F_Schlick, 다중 산란 에너지 보정 곱
//   디퓨즈  = Lambert
// 거칠기는 지각 거칠기(0..1)를 받아 a = r²로 쓴다. 0에 가까우면 수치가 터지므로 kMinRoughness로 막는다.
// 여기 함수는 테스트·DFG LUT 만들기용이다. 프레임마다 부르지 않는다.
#pragma once

#include <utility>
#include <vector>

namespace prism::gfx {

inline constexpr double kMinRoughness = 0.045;
inline constexpr double kPiD = 3.14159265358979323846;

double clamp_roughness(double r);
double d_ggx(double NoH, double a);
double v_smith_ggx_correlated(double NoV, double NoL, double a);
double f_schlick(double f0, double f90, double VoH);
// 다중 산란 보정 계수 (Fdez-Agüera 2019, Filament). dfg_y는 F=1일 때 단일 산란 반사율.
double energy_compensation(double f0, double dfg_y);
// 반 해머슬리 점 (0..1)²
std::pair<double, double> hammersley(unsigned i, unsigned n);
// DFG 적분: x = ∫ D·V·Fc·NoL, y = ∫ D·V·NoL. 스펙큘러 IBL = mix(x, y, f0)·사전 필터 환경.
std::pair<double, double> integrate_dfg(double NoV, double roughness, unsigned samples = 512);
// size×size LUT, 칸마다 (x, y). u = NoV, v = 거칠기 (텍셀 중심). 줄 j가 거칠기.
std::vector<float> build_dfg_lut(int size = 32, unsigned samples = 256);
// LUT를 쌍선형으로 읽는다 (셰이더의 선형 필터, 가장자리 고정과 같은 규칙)
std::pair<double, double> sample_dfg_lut(const std::vector<float>& lut, int size, double NoV, double roughness);

// 백색로 검사: 사방에서 세기 1인 빛이 올 때 나가는 빛(반사율). 흰 금속 + 보정이면 1에 가깝다.
// f0: 스펙큘러 반사율, diffuse: 디퓨즈 반사율, compensate: 다중 산란 보정
double white_furnace(double NoV, double roughness, double f0, double diffuse, bool compensate, unsigned samples = 4096);

// 셰이더와 같은 split-sum IBL: 고른 환경(세기 1)에서 나가는 빛. LUT 값으로 계산한다.
double split_sum_furnace(const std::vector<float>& lut, int size, double NoV, double roughness, double f0, double diffuse);

}  // namespace prism::gfx
