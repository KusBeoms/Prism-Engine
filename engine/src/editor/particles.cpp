#include "prism/editor/particles.hpp"

#include <algorithm>

#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

template <size_t N>
int name_index(const std::array<std::string_view, N>& names, const std::string& s, int d) {
  for (size_t i = 0; i < N; ++i)
    if (names[i] == s) return int(i);
  return d;
}

template <size_t N>
void read_arr(const Json& j, std::array<double, N>& out) {
  if (!j.is_arr() || j.size() != N) return;
  for (size_t i = 0; i < N; ++i)
    if (j[i].is_num()) out[i] = j[i].as_num();
}

Json arr3(const std::array<double, 3>& v) { return Json::numbers(v.begin(), v.end()); }
Json rgb(const std::array<double, 4>& v) { return Json::numbers(v.begin(), v.begin() + 3); }

}  // namespace

const char* particle_emitter_schema() {
  return R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "enabled":{"type":"boolean","default":true,"title":"내기 (끄면 산 입자만 마저 산다)"},
      "preset":{"type":"string","maxLength":32,"default":"smoke","title":"미리 설정 이름 (참고용)"},
      "rate":{"type":"number","minimum":0,"maximum":100000,"default":12,"title":"1초에 나오는 수"},
      "lifetime":{"type":"number","minimum":0.05,"maximum":600,"default":6,"title":"수명(초)"},
      "lifetime_jitter":{"type":"number","minimum":0,"maximum":1,"default":0.3,"title":"수명 들쭉날쭉"},
      "speed":{"type":"number","minimum":0,"maximum":1000,"default":1.2,"title":"처음 빠르기(m/s)"},
      "speed_jitter":{"type":"number","minimum":0,"maximum":1,"default":0.3,"title":"빠르기 들쭉날쭉"},
      "spread":{"type":"number","minimum":0,"maximum":180,"default":15,"title":"퍼짐 (원뿔 반각, 도)"},
      "direction":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,1,0],"title":"나오는 쪽 (노드 좌표)"},
      "shape":{"type":"string","enum":["point","sphere","box","disc"],"default":"point","title":"나오는 자리 모양 (점, 구, 상자, 원판)"},
      "shape_size":{"type":"array","items":{"type":"number","minimum":0,"maximum":100000},"minItems":3,"maxItems":3,"default":[0.2,0.2,0.2],"title":"모양 크기(m)","x-unit":"length"},
      "size_start":{"type":"number","minimum":0,"maximum":1000,"default":0.4,"title":"처음 크기(m)","x-unit":"length"},
      "size_end":{"type":"number","minimum":0,"maximum":1000,"default":3,"title":"끝 크기(m)","x-unit":"length"},
      "size_jitter":{"type":"number","minimum":0,"maximum":1,"default":0.2,"title":"크기 들쭉날쭉"},
      "color_start":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"default":[0.55,0.55,0.55],"title":"처음 색","x-widget":"color"},
      "opacity_start":{"type":"number","minimum":0,"maximum":1,"default":0.55,"title":"처음 불투명도"},
      "color_end":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"default":[0.45,0.45,0.45],"title":"끝 색","x-widget":"color"},
      "opacity_end":{"type":"number","minimum":0,"maximum":1,"default":0,"title":"끝 불투명도"},
      "emissive":{"type":"number","minimum":0,"maximum":1000,"default":0,"title":"스스로 내는 빛 (불·불꽃)"},
      "gravity":{"type":"number","minimum":-10,"maximum":10,"default":-0.03,"title":"중력 배수 (음수면 뜬다)"},
      "drag":{"type":"number","minimum":0,"maximum":100,"default":0.4,"title":"공기 저항(1/s)"},
      "wind":{"type":"number","minimum":0,"maximum":1,"default":0.8,"title":"바람 따르기"},
      "spin":{"type":"number","minimum":0,"maximum":3600,"default":20,"title":"돌기(도/s)"},
      "collide":{"type":"boolean","default":false,"title":"장면에 부딪히기","description":"건물·지형·메시에 튄다. 품질 낮음이나 그리기 설정 particle_collision을 끄면 월드 y=0 땅만"},
      "bounce":{"type":"number","minimum":0,"maximum":1,"default":0.3,"title":"튀는 비율"},
      "blend":{"type":"string","enum":["alpha","add"],"default":"alpha","title":"섞기 (알파, 더하기)","description":"알파는 연기·먼지, 더하기는 불·불꽃"},
      "lit":{"type":"boolean","default":true,"title":"해·하늘빛 받기"},
      "max_particles":{"type":"integer","minimum":1,"maximum":65536,"default":2000,"title":"최대 입자 수 (GPU 버퍼 크기)"}
    }})J";
}

gfx::ParticleParams particle_params(const Json& c) {
  gfx::ParticleParams p;
  if (!c.is_obj()) return p;
  p.rate = c.num("rate", p.rate);
  p.lifetime = c.num("lifetime", p.lifetime);
  p.lifetime_jitter = c.num("lifetime_jitter", p.lifetime_jitter);
  p.speed = c.num("speed", p.speed);
  p.speed_jitter = c.num("speed_jitter", p.speed_jitter);
  p.spread = c.num("spread", p.spread);
  read_arr(c["direction"], p.direction);
  p.shape = gfx::EmitShape(name_index(gfx::kEmitShapeNames, c.str("shape"), int(p.shape)));
  read_arr(c["shape_size"], p.shape_size);
  p.size_start = c.num("size_start", p.size_start);
  p.size_end = c.num("size_end", p.size_end);
  p.size_jitter = c.num("size_jitter", p.size_jitter);
  std::array<double, 3> cs{p.color_start[0], p.color_start[1], p.color_start[2]};
  std::array<double, 3> ce{p.color_end[0], p.color_end[1], p.color_end[2]};
  read_arr(c["color_start"], cs);
  read_arr(c["color_end"], ce);
  p.color_start = {cs[0], cs[1], cs[2], c.num("opacity_start", p.color_start[3])};
  p.color_end = {ce[0], ce[1], ce[2], c.num("opacity_end", p.color_end[3])};
  p.emissive = c.num("emissive", p.emissive);
  p.gravity = c.num("gravity", p.gravity);
  p.drag = c.num("drag", p.drag);
  p.wind = c.num("wind", p.wind);
  p.spin = c.num("spin", p.spin);
  p.collide = c.flag("collide", p.collide);
  p.bounce = c.num("bounce", p.bounce);
  p.blend = gfx::ParticleBlend(name_index(gfx::kParticleBlendNames, c.str("blend"), int(p.blend)));
  p.lit = c.flag("lit", p.lit);
  p.max_particles = std::clamp(int(c.num("max_particles", p.max_particles)), 1, gfx::kMaxParticlesPerEmitter);
  return p;
}

Json particle_json(const gfx::ParticleParams& p, bool enabled, const std::string& preset) {
  Json c = Json::object();
  c.set("enabled", enabled);
  c.set("preset", preset);
  c.set("rate", p.rate);
  c.set("lifetime", p.lifetime);
  c.set("lifetime_jitter", p.lifetime_jitter);
  c.set("speed", p.speed);
  c.set("speed_jitter", p.speed_jitter);
  c.set("spread", p.spread);
  c.set("direction", arr3(p.direction));
  c.set("shape", std::string(gfx::kEmitShapeNames[size_t(p.shape)]));
  c.set("shape_size", arr3(p.shape_size));
  c.set("size_start", p.size_start);
  c.set("size_end", p.size_end);
  c.set("size_jitter", p.size_jitter);
  c.set("color_start", rgb(p.color_start));
  c.set("opacity_start", p.color_start[3]);
  c.set("color_end", rgb(p.color_end));
  c.set("opacity_end", p.color_end[3]);
  c.set("emissive", p.emissive);
  c.set("gravity", p.gravity);
  c.set("drag", p.drag);
  c.set("wind", p.wind);
  c.set("spin", p.spin);
  c.set("collide", p.collide);
  c.set("bounce", p.bounce);
  c.set("blend", std::string(gfx::kParticleBlendNames[size_t(p.blend)]));
  c.set("lit", p.lit);
  c.set("max_particles", p.max_particles);
  return c;
}

std::vector<ParticleEmitter> particle_emitters(const Scene& scene) {
  std::vector<ParticleEmitter> out;
  for (const NodeId id : scene.with("particle_emitter")) {
    const Node& node = *scene.get(id);
    const Json& c = node.components["particle_emitter"];
    if (!c.is_obj()) continue;
    if (effective_flags(scene, id).hidden) continue;
    ParticleEmitter e;
    e.id = id;
    e.world = node_world(scene, id);
    e.params = particle_params(c);
    e.emitting = c.flag("enabled", true);
    out.push_back(std::move(e));
  }
  return out;
}

}  // namespace prism::editor
