// 지형 편집 명령 (C3b). 도시 원본의 terrain(높이 격자와 편집 목록)을 고친다.
// 실행 취소는 도시 명령처럼 x-undo의 city.get/city.put으로 원본을 통째로 앞뒤 바꾼다.
//
// terrain.brush        올리기·내리기·평평하게·부드럽게 붓 한 획                 [280]
// terrain.path         길을 따라 평평한 길을 내고 둘레를 깎고 메운다             [284]
// terrain.import       PNG·EXR·RAW 높이 지도를 격자로 가져온다                   [282]
// terrain.paint        흙·풀·바위 층을 붓으로 칠한다                            [281]
// terrain.foliage      풀·나무를 밀도로 칠한다 (지우개 포함)                      [283]
// terrain.edits        지형 편집 목록 (붓·길·평지·층·풀나무)
// terrain.edit.remove  편집 하나 지우기
// terrain.height       한 점의 땅 높이 (모든 편집과 도로가 깎은 뒤)
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <set>

#include "editor_impl.hpp"
#include "prism/city/city_model.hpp"
#include "prism/city/ground_cover.hpp"
#include "prism/city/preview_mesh.hpp"
#include "prism/city/terrain.hpp"
#include "prism/city/validate.hpp"
#include "prism/image/image.hpp"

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

const Json::Array& items(const Json& j) {
  static const Json::Array none;
  return j.is_arr() ? j.arr() : none;
}

// 키 하나를 고칠 수 있게 (없거나 꼴이 다르면 새로 둔다)
Json& slot(Json& o, const char* key, bool array) {
  if (array ? !o[key].is_arr() : !o[key].is_obj()) o.set(key, array ? Json::array() : Json::object());
  for (auto& [k, v] : o.obj())
    if (k == key) return v;
  return o;  // 닿지 않는다
}

std::string fresh_id(const Json& list, const char* prefix) {
  std::set<std::string> used;
  if (list.is_arr())
    for (const auto& o : list.arr()) used.insert(o.str("id"));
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

// 점 목록을 읽어 소수 둘째 자리로 맞춘다
bool read_pts(const Json& a, Json* out, std::size_t min_n) {
  if (!a.is_arr()) return false;
  Json r = Json::array();
  std::size_t n = 0;
  for (const auto& p : a.arr()) {
    if (!p.is_arr() || p.size() < 2 || !p[0].is_num() || !p[1].is_num()) return false;
    r.push(pt(p[0].as_num(), p[1].as_num()));
    ++n;
  }
  if (n < min_n) return false;
  *out = std::move(r);
  return true;
}

Json edit_json(const Json& e) {
  Json j = Json::object();
  j.set("id", e.str("id"));
  j.set("kind", e.str("kind"));
  if (e["mode"].is_str()) j.set("mode", e.str("mode"));
  if (e["r"].is_num()) j.set("radius", e["r"].as_num());
  if (e["amount"].is_num()) j.set("strength", e["amount"].as_num());
  else if (e["strength"].is_num()) j.set("strength", e["strength"].as_num());
  if (e["width"].is_num()) j.set("width", e["width"].as_num());
  if (e["pts"].is_arr()) j.set("points", double(e["pts"].size()));
  if (e["x"].is_num() && e["z"].is_num()) j.set("at", pt(e["x"].as_num(), e["z"].as_num()));
  else if (e["pts"].is_arr() && e["pts"].size() > 0) j.set("at", e["pts"][0]);
  if (e["roadId"].is_str()) j.set("road", e.str("roadId"));
  if (e["layer"].is_str()) j.set("layer", e.str("layer"));
  if (e["density"].is_num()) j.set("density", e["density"].as_num());
  if (e["erase"].is_bool()) j.set("erase", e["erase"].as_bool());
  return j;
}

// ---------------- 높이 지도 읽기 ----------------
struct HeightMap {
  int w = 0, h = 0;
  std::vector<double> v;  // 위에서 아래로, 값 그대로 (정규화 전)
  bool normalized = false;  // 0..1 값 (PNG·JPEG·8비트 등)
  std::string format;
};

std::string lower_ext(std::string_view path) {
  const auto dot = path.rfind('.');
  std::string e = dot == std::string_view::npos ? std::string() : std::string(path.substr(dot + 1));
  for (auto& ch : e) ch = char(std::tolower(static_cast<unsigned char>(ch)));
  return e;
}

bool read_raw(const std::string& path, int bits, int w, int h, HeightMap* out, std::string* why) {
  std::ifstream f(path, std::ios::binary);
  if (!f) { *why = "파일을 열 수 없음: " + path; return false; }
  std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  const std::size_t bpp = std::size_t(bits / 8);
  const std::size_t n = d.size() / bpp;
  if (n == 0) { *why = "빈 RAW 파일"; return false; }
  if (w <= 0 || h <= 0) {  // 크기를 안 주면 정사각형으로 본다
    const auto s = std::size_t(std::llround(std::sqrt(double(n))));
    if (s * s != n) { *why = "RAW 크기를 알 수 없다: raw_width·raw_height를 주세요 (값 " + std::to_string(n) + "개)"; return false; }
    w = h = int(s);
  }
  if (std::size_t(w) * std::size_t(h) > n) { *why = "RAW 파일이 주어진 크기보다 작다"; return false; }
  out->w = w;
  out->h = h;
  out->v.resize(std::size_t(w) * std::size_t(h));
  for (std::size_t i = 0; i < out->v.size(); ++i) {
    const uint8_t* p = &d[i * bpp];
    if (bits == 8) out->v[i] = p[0] / 255.0;
    else if (bits == 16) out->v[i] = (uint32_t(p[0]) | (uint32_t(p[1]) << 8)) / 65535.0;
    else {
      float fv;
      std::memcpy(&fv, p, 4);
      out->v[i] = std::isfinite(fv) ? double(fv) : 0.0;
    }
  }
  out->normalized = bits != 32;
  out->format = "raw" + std::to_string(bits);
  return true;
}

bool read_heightmap(const std::string& path, const Json& a, HeightMap* out, std::string* why) {
  const std::string ext = lower_ext(path);
  if (ext == "raw" || ext == "r16" || ext == "r32" || ext == "bin")
    return read_raw(path, int(a.num("raw_bits", ext == "r32" ? 32 : ext == "raw" || ext == "r16" || ext == "bin" ? 16 : 16)),
                    int(a.num("raw_width", 0)), int(a.num("raw_height", 0)), out, why);
  image::Image img;
  if (!image::load(path, &img, why)) return false;
  if (img.block != image::Block::None) { *why = "압축된 텍스처는 높이 지도로 쓸 수 없다"; return false; }
  out->w = int(img.width);
  out->h = int(img.height);
  out->format = img.format;
  const std::size_t n = std::size_t(img.width) * img.height;
  out->v.resize(n);
  if (!img.gray16.empty()) {
    for (std::size_t i = 0; i < n; ++i) out->v[i] = img.gray16[i] / 65535.0;
    out->normalized = true;
    out->format += "16";
  } else if (!img.rgbaf.empty()) {
    for (std::size_t i = 0; i < n; ++i) out->v[i] = std::isfinite(img.rgbaf[i * 4]) ? double(img.rgbaf[i * 4]) : 0.0;
    out->normalized = false;  // EXR·HDR은 값이 곧 미터
  } else {
    for (std::size_t i = 0; i < n; ++i) out->v[i] = img.rgba8[i * 4] / 255.0;
    out->normalized = true;
  }
  return true;
}

double sample_map(const HeightMap& m, double u, double v) {  // u, v: 0..1 (모서리 화소 가운데 기준)
  const double x = std::clamp(u, 0.0, 1.0) * (m.w - 1), y = std::clamp(v, 0.0, 1.0) * (m.h - 1);
  const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
  const int x1 = std::min(x0 + 1, m.w - 1), y1 = std::min(y0 + 1, m.h - 1);
  const double fx = x - x0, fy = y - y0;
  auto at = [&](int xx, int yy) { return m.v[std::size_t(yy) * std::size_t(m.w) + std::size_t(xx)]; };
  return (at(x0, y0) * (1 - fx) + at(x1, y0) * fx) * (1 - fy) + (at(x0, y1) * (1 - fx) + at(x1, y1) * fx) * fy;
}

constexpr const char* kUndo = R"("x-undo":{"read":"city.get","write":"city.put"})";
// 붓은 누르고 있는 동안 점이 많이 쌓인다
const std::string kBrushPts = R"({"type":"array","minItems":1,"maxItems":)" + std::to_string(city::kMaxBrushPoints) +
    R"(,"title":"점 [x, z]","items":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2}})";
constexpr const char* kPts = R"({"type":"array","minItems":1,"maxItems":500,"title":"점 [x, z]",
    "items":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2}})";

std::string schema(const char* title, const std::string& rest, bool undo = true) {
  std::string s = std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"terrain",)J";
  if (undo) s += std::string(kUndo) + ",";
  return s + R"J("additionalProperties":false,)J" + rest + "}";
}

}  // namespace

void Editor::Impl::register_terrain_commands() {
  Editor& E = ed;

  auto current = [&E]() -> Json {
    const Json& c = E.scene().city();
    return c.is_obj() ? c : Editor::city_blank();
  };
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
    if (!m.ok()) result.set("error", m.error());
    return ok(std::move(result));
  };

  // ---------------- 붓 ----------------
  static const std::string brush_schema = schema("지형 붓",
      std::string(R"J("x-preview":true,"required":["pts"],"properties":{"pts":)J") + kBrushPts + R"J(,
          "mode":{"type":"string","enum":["raise","lower","flatten","smooth"],"default":"raise","title":"붓"},
          "radius":{"type":"number","minimum":0.5,"maximum":200,"default":15,"title":"반경(m)"},
          "strength":{"type":"number","minimum":0,"maximum":50,"default":2,
            "title":"세기 (올리기·내리기는 m, times를 주면 1초에 m. 평평하게·부드럽게는 0..1)"},
          "times":{"type":"array","minItems":1,"maxItems":)J" + std::to_string(city::kMaxBrushPoints) + R"J(,"items":{"type":"number","minimum":0,"maximum":600},
            "title":"점마다 머문 시간(초)","description":"pts와 길이가 같다. 주면 붓을 누르고 있는 것처럼 점마다 그 시간만큼 쌓인다. 없으면 획 전체가 한 번에 들어간다"}})J");
  def("terrain.brush", "지형 붓 한 획: 점들을 지나며 반경 안의 땅을 올리거나(raise) 내리거나(lower) "
      "평평하게(flatten, 획이 지난 곳의 평균 높이로, times를 주면 시작한 자리의 높이로) 부드럽게(smooth) 한다. 도로를 깎기 전에 들어간다. "
      "times로 점마다 머문 시간을 주면 누르고 있는 붓처럼 시간만큼 쌓인다",
      brush_schema.c_str(), [current, commit](const Json& a) {
        Json c = current();
        Json pts;
        if (!read_pts(a["pts"], &pts, 1)) return err("점 [x, z]가 하나 이상 있어야 한다");
        const std::string mode = a.str("mode", "raise");
        const double strength = a.num("strength", 2);
        const bool lift = mode == "raise" || mode == "lower";
        Json& t = slot(c, "terrain", false);
        Json& edits = slot(t, "edits", true);
        const std::string id = fresh_id(edits, "t-b-");
        Json e = Json::object();
        e.set("kind", "brush");
        e.set("id", id);
        e.set("mode", mode);
        e.set("r", r2(a.num("radius", 15)));
        // 올리기·내리기는 높이(m)를 amount에, 평평하게·부드럽게는 0..1 세기를 strength에
        e.set("strength", lift ? 1.0 : r2(std::min(strength, 1.0)));
        if (lift) e.set("amount", r2(strength));
        e.set("pts", std::move(pts));
        if (a["times"].is_arr()) {
          if (a["times"].size() != e["pts"].size()) return err("times는 pts와 길이가 같아야 한다");
          Json times = Json::array();
          for (const auto& v : a["times"].arr()) times.push(std::round(v.as_num() * 1000) / 1000);
          e.set("times", std::move(times));
        }
        edits.push(std::move(e));
        Json r = Json::object();
        r.set("id", id);
        static const std::map<std::string, std::string> names = {
            {"raise", "올리기"}, {"lower", "내리기"}, {"flatten", "평평하게"}, {"smooth", "부드럽게"}};
        return commit(std::move(c), "지형: " + names.at(mode), std::move(r));
      });

  // ---------------- 길 깎고 메우기 ----------------
  static const std::string path_schema = schema("길 따라 깎고 메우기",
      std::string(R"J("x-preview":true,"required":["pts"],"properties":{"pts":)J") + kPts + R"J(,
          "width":{"type":"number","minimum":0.5,"maximum":200,"default":8,"title":"길 폭(m)"},
          "cut":{"type":"number","minimum":0,"maximum":50,"default":2,"title":"깎는 비탈 (가로/세로)"},
          "fill":{"type":"number","minimum":0,"maximum":50,"default":2,"title":"메우는 비탈 (가로/세로)"},
          "shoulder":{"type":"number","minimum":0,"maximum":100,"default":1,"title":"길섶(m)"},
          "y0":{"type":"number","minimum":-400,"maximum":400,"title":"시작 높이(m, 없으면 그 자리 땅)"},
          "y1":{"type":"number","minimum":-400,"maximum":400,"title":"끝 높이(m, 없으면 그 자리 땅)"}})J");
  def("terrain.path", "점을 잇는 길을 따라 땅을 평평하게 깎고 메운다. 길 높이는 시작에서 끝까지 곧게 바뀌고, "
      "길 밖은 cut·fill 비탈로 원래 땅에 이어진다. 도로는 만들지 않는다",
      path_schema.c_str(), [current, commit](const Json& a) {
        Json c = current();
        Json pts;
        if (!read_pts(a["pts"], &pts, 2)) return err("점 [x, z]가 둘 이상 있어야 한다");
        Json& t = slot(c, "terrain", false);
        Json& edits = slot(t, "edits", true);
        const std::string id = fresh_id(edits, "t-p-");
        Json e = Json::object();
        e.set("kind", "path");
        e.set("id", id);
        e.set("pts", std::move(pts));
        e.set("width", r2(a.num("width", 8)));
        e.set("cut", r2(a.num("cut", 2)));
        e.set("fill", r2(a.num("fill", 2)));
        e.set("shoulder", r2(a.num("shoulder", 1)));
        if (a["y0"].is_num()) e.set("y0", r2(a["y0"].as_num()));
        if (a["y1"].is_num()) e.set("y1", r2(a["y1"].as_num()));
        edits.push(std::move(e));
        Json r = Json::object();
        r.set("id", id);
        return commit(std::move(c), "지형: 길 깎고 메우기", std::move(r));
      });

  // ---------------- 땅 층 칠하기 (281) ----------------
  static const std::string paint_schema = schema("땅 층 칠하기",
      std::string(R"J("x-preview":true,"required":["pts"],"properties":{"pts":)J") + kPts + R"J(,
          "layer":{"type":"string","enum":["dirt","grass","rock","clear"],"default":"grass","title":"층 (흙·풀·바위·지우기)"},
          "radius":{"type":"number","minimum":0.5,"maximum":200,"default":10,"title":"반경(m)"},
          "strength":{"type":"number","minimum":0,"maximum":1,"default":0.6,"title":"세기 (0..1)"}})J");
  def("terrain.paint", "흙(dirt)·풀(grass)·바위(rock) 층을 붓으로 칠한다. 획 가운데일수록 세게 덮고, "
      "clear는 칠한 층을 걷어 높이에 따른 바탕색으로 돌린다",
      paint_schema.c_str(), [current, commit](const Json& a) {
        Json c = current();
        Json pts;
        if (!read_pts(a["pts"], &pts, 1)) return err("점 [x, z]가 하나 이상 있어야 한다");
        const std::string layer = a.str("layer", "grass");
        Json& t = slot(c, "terrain", false);
        Json& list = slot(t, "paint", true);
        const std::string id = fresh_id(list, "t-l-");
        Json e = Json::object();
        e.set("id", id);
        e.set("layer", layer);
        e.set("r", r2(a.num("radius", 10)));
        e.set("strength", r2(std::clamp(a.num("strength", 0.6), 0.0, 1.0)));
        e.set("pts", std::move(pts));
        list.push(std::move(e));
        Json r = Json::object();
        r.set("id", id);
        static const std::map<std::string, std::string> names = {
            {"dirt", "흙"}, {"grass", "풀"}, {"rock", "바위"}, {"clear", "층 지우기"}};
        return commit(std::move(c), "지형: " + names.at(layer) + " 칠하기", std::move(r));
      });

  // ---------------- 풀·나무 밀도 칠하기 (283) ----------------
  static const std::string foliage_schema = schema("풀·나무 칠하기",
      std::string(R"J("x-preview":true,"required":["pts"],"properties":{"pts":)J") + kPts + R"J(,
          "kind":{"type":"string","enum":["grass","tree"],"default":"grass","title":"풀 / 나무"},
          "radius":{"type":"number","minimum":0.5,"maximum":200,"default":10,"title":"반경(m)"},
          "density":{"type":"number","minimum":0,"maximum":100,"default":40,"title":"밀도 (100m²마다 그루 수)"},
          "erase":{"type":"boolean","default":false,"title":"지우개 (획 안의 풀·나무를 뺀다)"}})J");
  def("terrain.foliage", "풀이나 나무를 밀도로 칠한다. 획이 지난 곳에 100m²마다 density 그루쯤 심고 "
      "(같은 곳을 다시 칠하면 새 밀도로 바뀐다), erase는 그 자리를 비운다. 도로와 건물 자리는 비운다",
      foliage_schema.c_str(), [current, commit](const Json& a) {
        Json c = current();
        Json pts;
        if (!read_pts(a["pts"], &pts, 1)) return err("점 [x, z]가 하나 이상 있어야 한다");
        const std::string kind = a.str("kind", "grass");
        const bool erase = a.flag("erase", false);
        Json& t = slot(c, "terrain", false);
        Json& list = slot(t, "foliage", true);
        const std::string id = fresh_id(list, "t-f-");
        Json e = Json::object();
        e.set("id", id);
        e.set("kind", kind);
        e.set("r", r2(a.num("radius", 10)));
        e.set("density", r2(std::clamp(a.num("density", 40), 0.0, 100.0)));
        if (erase) e.set("erase", true);
        e.set("pts", std::move(pts));
        list.push(std::move(e));
        Json r = Json::object();
        r.set("id", id);
        return commit(std::move(c), std::string("지형: ") + (kind == "tree" ? "나무" : "풀") + (erase ? " 지우기" : " 칠하기"),
                      std::move(r));
      });

  // ---------------- 높이 지도 가져오기 ----------------
  static const std::string import_schema = schema("높이 지도 가져오기",
      R"J("required":["path"],"properties":{"path":{"type":"string","title":"파일 (PNG·EXR·RAW·JPEG·TGA·HDR)"},
          "fit":{"type":"string","enum":["grid","image"],"default":"grid",
            "title":"크기 (grid: 지금 땅 넓이에 맞춘다, image: 화소 하나를 5m 칸 하나로)"},
          "values":{"type":"string","enum":["auto","normalized","metres"],"default":"auto",
            "title":"값 (auto: EXR·HDR·32비트 RAW는 미터, 나머지는 0..1)"},
          "min_height":{"type":"number","minimum":-400,"maximum":400,"default":0,"title":"검정의 높이(m)"},
          "max_height":{"type":"number","minimum":-400,"maximum":400,"default":100,"title":"흰색의 높이(m)"},
          "raw_width":{"type":"integer","minimum":0,"maximum":16384,"default":0,"title":"RAW 가로 (0이면 정사각형)"},
          "raw_height":{"type":"integer","minimum":0,"maximum":16384,"default":0,"title":"RAW 세로"},
          "raw_bits":{"type":"integer","enum":[8,16,32],"default":16,"title":"RAW 비트 (16은 부호 없는 리틀엔디언, 32는 float)"},
          "clear_edits":{"type":"boolean","default":false,"title":"붓·길 편집도 지운다"}})J");
  def("terrain.import", "높이 지도(PNG 8·16비트, EXR, RAW 8·16·32비트, JPEG·TGA·HDR)를 지형 높이 격자로 가져온다. "
      "그림의 오른쪽이 +x, 아래쪽이 +z다. 도로는 그대로 두고 다시 깎는다",
      import_schema.c_str(), [current, commit](const Json& a) {
        HeightMap hm;
        std::string why;
        if (!read_heightmap(a.str("path"), a, &hm, &why)) return err(why);
        if (hm.w < 2 || hm.h < 2) return err("높이 지도가 너무 작다 (2×2 이상)");
        const std::string vals = a.str("values", "auto");
        const bool normalized = vals == "auto" ? hm.normalized : vals == "normalized";
        const double lo = a.num("min_height", 0), hi = a.num("max_height", 100);
        Json c = current();
        Json& t = slot(c, "terrain", false);
        Json& g = slot(t, "grid", false);
        constexpr double cell = 5;
        int cols = int(g.num("cols", 0)), rows = int(g.num("rows", 0));
        double x0 = g.num("x0", 0), z0 = g.num("z0", 0);
        if (a.str("fit", "grid") == "image" || cols < 2 || rows < 2) {
          // 화소 하나가 칸 하나. 지금 땅의 가운데를 지키고 4000칸·200만 칸을 넘지 않게 줄인다
          const double cx = cols > 1 ? x0 + (cols - 1) * cell / 2 : 0, cz = rows > 1 ? z0 + (rows - 1) * cell / 2 : 0;
          double s = std::min({1.0, 4000.0 / hm.w, 4000.0 / hm.h, std::sqrt(2000000.0 / (double(hm.w) * hm.h))});
          cols = std::max(2, int(std::floor(hm.w * s)));
          rows = std::max(2, int(std::floor(hm.h * s)));
          x0 = std::round((cx - (cols - 1) * cell / 2) / cell) * cell;
          z0 = std::round((cz - (rows - 1) * cell / 2) / cell) * cell;
        }
        std::vector<double> cm(std::size_t(cols) * std::size_t(rows));
        double mn = 1e30, mx = -1e30;
        for (int j = 0; j < rows; ++j)
          for (int i = 0; i < cols; ++i) {
            const double raw = sample_map(hm, double(i) / (cols - 1), double(j) / (rows - 1));
            const double y = std::clamp(normalized ? lo + (hi - lo) * raw : raw, -399.0, 399.0);
            mn = std::min(mn, y);
            mx = std::max(mx, y);
            cm[std::size_t(j) * std::size_t(cols) + std::size_t(i)] = std::round(y * 100);
          }
        Json ng = Json::object();
        ng.set("cell", cell);
        ng.set("x0", x0);
        ng.set("z0", z0);
        ng.set("cols", cols);
        ng.set("rows", rows);
        ng.set("encoding", "delta-cm-b64");
        ng.set("data", city::encode_heights(cm));
        g = std::move(ng);
        if (a.flag("clear_edits", false)) {
          Json kept = Json::array();
          for (const auto& e : items(t["edits"]))
            if (e.str("kind") != "brush" && e.str("kind") != "path") kept.push(e);
          t.set("edits", std::move(kept));
        }
        Json r = Json::object();
        r.set("format", hm.format);
        Json size = Json::array();
        size.push(hm.w);
        size.push(hm.h);
        r.set("image", std::move(size));
        r.set("cols", cols);
        r.set("rows", rows);
        r.set("min", r2(mn));
        r.set("max", r2(mx));
        return commit(std::move(c), "지형: 높이 지도 가져오기", std::move(r));
      });

  // ---------------- 목록·지우기·높이 ----------------
  def("terrain.edits", "지형 편집 목록: 평지(pad)·도로 깎기(corridor)·붓(brush)·길(path)·층 칠하기(paint)·풀나무(foliage). "
      "grass·trees는 지금 심긴 칠한 풀 포기·나무 수",
      R"J({"type":"object","title":"지형 편집 목록","x-readonly":true,"x-group":"terrain","additionalProperties":false,"properties":{}})J",
      [&E, current](const Json&) {
        const Json c = current();
        Json list = Json::array();
        for (const auto& e : items(c["terrain"]["edits"])) list.push(edit_json(e));
        for (const auto& e : items(c["terrain"]["paint"])) {
          Json j = edit_json(e);
          j.set("kind", "paint");
          list.push(std::move(j));
        }
        for (const auto& e : items(c["terrain"]["foliage"])) {
          Json j = edit_json(e);
          j.set("kind", "foliage");
          j.set("plant", e.str("kind"));
          list.push(std::move(j));
        }
        const Json& g = c["terrain"]["grid"];
        Json r = Json::object();
        r.set("edits", std::move(list));
        Json size = Json::array();
        size.push(g.num("cols", 0));
        size.push(g.num("rows", 0));
        r.set("grid", std::move(size));
        r.set("origin", pt(g.num("x0", 0), g.num("z0", 0)));
        r.set("cell", g.num("cell", 5));
        const auto& mesh = E.city_model().mesh();
        r.set("grass", mesh.grass);
        r.set("trees", mesh.painted_trees);
        if (mesh.foliage_capped) r.set("capped", true);
        return ok(std::move(r));
      });
  static const std::string remove_schema = schema("지형 편집 지우기",
      R"J("required":["id"],"properties":{"id":{"type":"string","title":"편집 id"}})J");
  def("terrain.edit.remove", "지형 편집 하나를 지운다 (붓·길·평지·도로 깎기·층·풀나무)", remove_schema.c_str(),
      [current, commit](const Json& a) {
        Json c = current();
        Json& t = slot(c, "terrain", false);
        bool found = false;
        for (const char* key : {"edits", "paint", "foliage"}) {
          if (!t[key].is_arr()) continue;
          Json kept = Json::array();
          for (const auto& e : items(t[key])) {
            if (e.str("id") == a.str("id")) found = true;
            else kept.push(e);
          }
          t.set(key, std::move(kept));
        }
        if (!found) return err("없는 지형 편집: " + a.str("id"));
        return commit(std::move(c), "지형: 편집 지우기");
      });
  def("terrain.height", "한 점의 땅 높이(m). 붓·길·평지와 도로 깎기를 모두 지난 높이",
      R"J({"type":"object","title":"땅 높이","x-readonly":true,"x-group":"terrain","additionalProperties":false,
          "required":["x","z"],"properties":{"x":{"type":"number"},"z":{"type":"number"}}})J",
      [&E](const Json& a) {
        const auto& m = E.city_model();
        const auto* res = m.result();
        if (!res && m.empty()) {  // 도시(땅)가 없는 씬
          Json r = Json::object();
          r.set("inside", false);
          return ok(std::move(r));
        }
        if (!res) return err(m.ok() ? "지형이 없다" : m.error());
        const auto& t = res->base.debug.terrainFinal;
        const double x = a.num("x", 0), z = a.num("z", 0);
        const bool inside = t.cols > 1 && t.rows > 1 && x >= t.x0 && z >= t.z0 && x <= t.x0 + (t.cols - 1) * t.cell &&
                            z <= t.z0 + (t.rows - 1) * t.cell;
        Json r = Json::object();
        r.set("inside", inside);
        if (inside) r.set("y", std::round(city::sample_bilinear(t, x, z) * 1000) / 1000);
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
