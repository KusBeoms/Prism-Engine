// city/gen/place-cfg.ts 이식.
#include "prism/city/place_cfg.hpp"

#include <map>

namespace prism::city {
namespace {
struct Named { std::string_view name; StyleCfg cfg; };
const std::array<Named, 9>& styles() {
  static const std::array<Named, 9> t{{
      {"house", {13.5, 24, 6, 2, 4, {8, 12}, {7, 10}, {1, 2, 3}, {4, 5, 1.5}, 3.0, 1.0, 2.1, "none", 32}},
      {"shop", {12.5, 22, 3, 1.5, 3, {9, 12}, {11, 16}, {1, 2, 3}, {4, 4, 1.5}, 4.2, 1.8, 2.4, "forecourt", 70}},
      {"apartment", {60, 46, 15, 4, 4, {24, 40}, {13, 15}, {5, 8, 12}, {3, 4, 2}, 3.0, 2.0, 2.4, "lot", 150}},
      {"office", {28, 34, 6, 3, 4, {16, 24}, {14, 20}, {4, 7, 12}, {3, 4, 2}, 3.8, 2.0, 2.4, "forecourt", 120}},
      {"highrise", {44, 48, 8, 5, 5, {24, 36}, {20, 30}, {15, 25, 38}, {3, 4, 2}, 3.8, 2.0, 2.4, "none", 300}},
      {"civic", {40, 38, 14, 5, 5, {24, 34}, {18, 26}, {2, 3, 4}, {3, 4, 2}, 3.8, 2.0, 2.4, "lot", 200}},
      {"barn", {36, 40, 8, 4, 4, {18, 30}, {14, 22}, {1}, {1}, 5.0, 2.0, 2.4, "forecourt", 150}},
      {"lodge", {28, 36, 8, 4, 5, {9, 13}, {8, 11}, {1, 2}, {4, 3}, 3.0, 1.0, 2.1, "none", 36}},
      {"landmark", {44, 44, 10, 5, 5, {24, 34}, {20, 28}, {2, 3}, {1, 1}, 3.8, 2.0, 2.4, "lot", 200}},
  }};
  return t;
}
}  // namespace

const StyleCfg& style_cfg(std::string_view style) {
  for (const auto& n : styles()) if (n.name == style) return n.cfg;
  return styles()[0].cfg;
}
bool is_style(std::string_view style) {
  for (const auto& n : styles()) if (n.name == style) return true;
  return false;
}
Setback fit_setback(std::string_view style, double lotD) {
  const auto& c = style_cfg(style);
  const double k = (style == "house" || style == "shop" || style == "lodge" || style == "office" || style == "barn") ? 0 : 0.6;
  const double minF = k != 0 ? c.front * k : 2, minR = k != 0 ? c.rear * k : 1, dMin = js::max(6, c.d[0] * 0.6);
  if (lotD <= 0) return {minF, minR};
  const double slack = lotD - (c.front + c.rear + dMin);
  if (slack >= 0) return {c.front, c.rear};
  const double t = js::max(0, 1 + slack / js::max(1e-6, (c.front - minF) + (c.rear - minR)));
  return {minF + (c.front - minF) * t, minR + (c.rear - minR) * t};
}
double min_lot_d(std::string_view style) {
  static const std::map<std::string_view, double> m{{"house", 9}, {"lodge", 9}, {"shop", 10}, {"office", 16}, {"apartment", 24}, {"highrise", 26}, {"civic", 24}, {"barn", 18}, {"landmark", 30}};
  const auto it = m.find(style);
  return it == m.end() ? 9 : it->second;
}
double fit_side(std::string_view style, double lotW) {
  const auto& c = style_cfg(style);
  return js::max(1.5, js::min(c.side, (lotW - c.w[0] * 0.75) / 2));
}
double use_density(std::string_view use) {
  static const std::map<std::string_view, double> m{{"residential", 0.8}, {"commercial", 0.9}, {"office", 0.85}, {"industrial", 0.7}, {"civic", 0.6}, {"park", 0}, {"nature", 0}, {"farm", 0.3}, {"water", 0}};
  const auto it = m.find(use);
  return it == m.end() ? 0 : it->second;
}
bool buildable(std::string_view use) {
  return use == "residential" || use == "commercial" || use == "office" || use == "industrial" || use == "civic" || use == "farm";
}
double density_of(const ZoneSource& z) { return z.density ? *z.density : use_density(z.use); }
std::optional<std::string> zone_style(const ZoneSource& z) {
  if (!buildable(z.use)) return std::nullopt;
  if (z.style) return *z.style;
  const double d = density_of(z);
  if (z.use == "residential") return std::string("house");
  if (z.use == "commercial") return std::string("shop");
  if (z.use == "office") return std::string(d >= 0.75 ? "highrise" : "office");
  if (z.use == "industrial") return std::string("barn");
  if (z.use == "civic") return std::string("civic");
  return std::string("lodge");
}
const std::array<double, 3>* coverage_tab(std::string_view key) {
  static const std::map<std::string_view, std::array<double, 3>> m{
      {"highrise", {0.10, 0.125, 0.15}}, {"office", {0.15, 0.18, 0.22}}, {"commercial", {0.15, 0.175, 0.20}}, {"shop", {0.15, 0.175, 0.20}},
      {"apartment", {0.28, 0.30, 0.34}}, {"house", {0.38, 0.40, 0.45}}, {"residential", {0.38, 0.40, 0.45}},
      {"civic", {0.20, 0.25, 0.30}}, {"industrial", {0.08, 0.10, 0.14}}, {"farm", {0.08, 0.12, 0.16}}, {"lodge", {0.08, 0.12, 0.16}}, {"barn", {0.08, 0.10, 0.14}},
      {"park", {0.70, 0.76, 0.90}}, {"nature", {0.70, 0.80, 0.92}}};
  const auto it = m.find(key);
  return it == m.end() ? nullptr : &it->second;
}
const Foot* foot(std::string_view key) {
  static const std::map<std::string_view, Foot> m{
      {"lamp", {0.3, 7, 0, 0, false, "lamp.street"}}, {"tree.round", {0.35, 6, 0, 0, false, "tree.round"}}, {"tree.pine", {0.32, 7, 0, 0, false, "tree.pine"}},
      {"bench", {1.25, 1, 1.2, 0.35, true, "bench.wood"}}, {"sign", {0.15, 2.8, 0, 0, false, "sign.road"}}, {"signal", {0.25, 5.6, 0, 0, false, "signal.pole"}},
      {"bin", {0.34, 0.9, 0, 0, false, "bin.street"}}, {"bollard", {0.16, 0.9, 0, 0, false, "bollard.short"}}, {"shrub", {0.5, 1, 0, 0, false, "shrub.round"}}};
  const auto it = m.find(key);
  return it == m.end() ? nullptr : &it->second;
}
const Species* species(std::string_view name) {
  static const std::array<Species, 2> s{{{"round", "tree.round", {2.4, 3.8}, 0.35, 6.5}, {"pine", "tree.pine", {1.8, 2.6}, 0.32, 8}}};
  for (const auto& x : s) if (x.name == name) return &x;
  return nullptr;
}
std::optional<std::string> fallback_style(std::string_view style) {
  if (style == "highrise") return std::string("office");
  if (style == "office") return std::string("shop");
  if (style == "apartment") return std::string("house");
  if (style == "civic") return std::string("office");
  if (style == "landmark") return std::string("civic");
  return std::nullopt;
}
}  // namespace prism::city
