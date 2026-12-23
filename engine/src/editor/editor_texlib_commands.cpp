// 온라인 재질 라이브러리 명령 (플러그인 prism.texlib): texlib.status, texlib.configure, texlib.catalog, texlib.preview, texlib.fetch.
// Hugging Face 데이터셋(기본 kusbeoms/prism-material-library)의 목록을 받아 보여 주고, 미리보기를 받고,
// 고른 재질의 원본 그림(바탕색·법선·ARM)을 캐시(<작업 폴더>/assets/texlib/<id>/)에 받아 .pmat 재질을 만든다.
// 내려받기는 비동기다: fetch는 "downloading"을 돌려주고, 다 받으면 재질이 생기며 알림이 뜬다(status의 materials에도 보인다).
// 에디터 화면과 MCP 도구는 같은 명령을 부른다. 매 프레임 Editor::texlib_tick()이 끝난 내려받기를 처리한다.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "editor_impl.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/texlib.hpp"
#include "prism/image/image.hpp"

namespace prism::editor {
namespace fs = std::filesystem;

namespace {
constexpr const char* kPlugin = "prism.texlib";
using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string s8(const fs::path& p) {
  const std::u8string u = p.generic_u8string();
  return std::string(u.begin(), u.end());
}

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string top_category(const std::string& c) { return c.substr(0, c.find('/')); }

// 그림의 채널 평균 (0..1). 못 읽으면 -1.
float channel_mean(const std::string& path, int channel) {
  image::Image img;
  std::string error;
  if (!image::load(path, &img, &error)) return -1;
  if (img.block != image::Block::None && !image::decompress_blocks(img, &error)) return -1;
  if (img.hdr()) image::to_rgba8(img);
  if (img.rgba8.empty()) return -1;
  // 큰 그림도 빠르게: 최대 64×64 점만 본다
  const uint32_t step_x = std::max(1u, img.width / 64), step_y = std::max(1u, img.height / 64);
  double sum = 0;
  size_t n = 0;
  for (uint32_t y = 0; y < img.height; y += step_y)
    for (uint32_t x = 0; x < img.width; x += step_x) {
      sum += img.rgba8[(size_t(y) * img.width + x) * 4 + size_t(channel)];
      ++n;
    }
  return n ? float(sum / double(n) / 255.0) : -1.0f;
}

}  // namespace

struct Editor::Impl::Texlib {
  Downloader dl;
  std::string base = kTexlibDefaultBase;
  enum class State { None, Loading, Ready, Error } state = State::None;
  std::string error;
  int skipped = 0;
  std::vector<TexlibEntry> entries;
  std::map<std::string, size_t, std::less<>> by_id;
  bool previews_missing = false;  // 데이터셋에 previews/가 없음 → 바탕색 그림으로 미리보기
  uint64_t index_ticket = 0;
  std::map<std::string, uint64_t, std::less<>> sizes;  // 경로 → 바이트 수 (manifest.json)
  uint64_t sizes_ticket = 0;
  // 미리보기: id → 받는 중 표 (0이면 끝)
  std::map<std::string, uint64_t, std::less<>> preview_tickets;
  std::map<std::string, std::string, std::less<>> preview_errors;
  // 재질 받기: id → 남은 표들
  struct Fetch {
    std::set<uint64_t> tickets;
    std::string error;
  };
  std::map<std::string, Fetch, std::less<>> fetches;
  std::map<std::string, std::string, std::less<>> made;  // texlib id → 재질 id (이번 실행)
  std::vector<std::string> recent;                        // 최근 끝난 받기 (status가 보여 준다)
};

// 캐시 폴더: 작업 폴더의 assets/texlib (작업 폴더가 없으면 임시 폴더)
static std::string texlib_cache(Editor::Impl& I) {
  const std::string lib = I.library_dir();
  if (!lib.empty()) return s8(u8(lib) / "texlib");
  // 웹(WASM)은 예외를 끄고 빌드하므로 던지는 판을 쓰면 엔진이 멈춘다. 임시 폴더를 못 찾으면 /tmp
  std::error_code ec;
  fs::path tmp = fs::temp_directory_path(ec);
  if (ec || tmp.empty()) tmp = "/tmp";
  return s8(tmp / "prism-texlib");
}

// 다 받은 재질의 그림으로 .pmat을 만든다 (이미 만들었으면 그것). 결과 {material, name, path}
static Json texlib_build(Editor::Impl& I, const std::string& id, std::string* why) {
  Editor::Impl::Texlib& T = *I.texlib;
  auto e = T.by_id.find(id);
  if (e == T.by_id.end()) {
    *why = "목록에 없는 재질: " + id;
    return {};
  }
  const TexlibEntry& en = T.entries[e->second];
  if (auto m = T.made.find(id); m != T.made.end())
    if (const Material* mat = material_store().resolve(m->second)) {
      Json r = Json::object();
      r.set("material", mat->id);
      r.set("name", mat->name);
      r.set("path", material_store().path_of(mat->id));
      return r;
    }
  const fs::path cache = u8(texlib_cache(I));
  const std::string lib = I.library_dir();
  // 재질 파일 폴더에서 본 상대 경로 (캐시가 작업 폴더 안이면)
  auto map_path = [&](const std::string& rel) -> std::string {
    if (rel.empty()) return {};
    const fs::path abs = cache / u8(rel);
    if (!lib.empty()) return s8(fs::path("texlib") / u8(rel));
    return s8(abs);
  };
  Material m;
  m.name = en.name;
  m.base_color = {1, 1, 1};
  m.base_map = map_path(en.base);
  m.normal_map = map_path(en.normal);
  // ARM(R 가림, G 거칠기, B 금속도) 한 장을 세 칸에. 금속이 아니면 금속도는 0으로 두고 그림을 비운다
  if (!en.arm.empty()) {
    m.roughness = 1;
    m.roughness_map = m.ao_map = map_path(en.arm);
    if (channel_mean(s8(cache / u8(en.arm)), 2) >= 0.02f) {
      m.metallic = 1;
      m.metallic_map = m.roughness_map;
    }
  } else {
    if (!en.roughness.empty()) {
      m.roughness = 1;
      m.roughness_map = map_path(en.roughness);
    }
    m.ao_map = map_path(en.ao);
  }
  const Material* put = material_store().put(std::move(m));
  if (!lib.empty()) {
    std::string error;
    if (!material_store().save(*put, lib, &error)) I.ed.notify("warn", "재질을 저장하지 못함: " + error, "texlib");
  }
  T.made[id] = put->id;
  I.ed.touch_assets();
  // 다음 실행에서도 같은 재질을 쓰도록 캐시에 적어 둔다
  {
    std::error_code ec;
    fs::create_directories(cache / u8(id), ec);
    std::ofstream(cache / u8(id) / "material.id") << put->id;
  }
  Json r = Json::object();
  r.set("material", put->id);
  r.set("name", put->name);
  r.set("path", material_store().path_of(put->id));
  return r;
}

void Editor::texlib_tick() {
  Impl& I = *impl_;
  if (!I.texlib) return;
  Impl::Texlib& T = *I.texlib;
  for (Downloader::Done& d : T.dl.poll()) {
    // 목록
    if (d.ticket == T.index_ticket) {
      T.index_ticket = 0;
      if (!d.ok) {
        T.state = Impl::Texlib::State::Error;
        T.error = "목록을 받지 못함: " + d.error;
        notify("warn", T.error, "texlib");
        continue;
      }
      std::ifstream in(u8(d.dest), std::ios::binary);
      std::stringstream ss;
      ss << in.rdbuf();
      T.entries = texlib_parse_index(ss.str(), &T.skipped);
      T.by_id.clear();
      for (size_t i = 0; i < T.entries.size(); ++i) T.by_id[T.entries[i].id] = i;
      T.state = T.entries.empty() ? Impl::Texlib::State::Error : Impl::Texlib::State::Ready;
      if (T.entries.empty()) T.error = "목록에 쓸 수 있는 재질이 없음";
      else T.sizes_ticket = T.dl.start(T.base + "manifest.json", s8(u8(texlib_cache(I)) / "manifest.json"));
      continue;
    }
    // 파일 크기 표: 없어도 받기는 된다 (크기만 모른다)
    if (d.ticket == T.sizes_ticket) {
      T.sizes_ticket = 0;
      if (!d.ok) continue;
      std::ifstream in(u8(d.dest), std::ios::binary);
      std::stringstream ss;
      ss << in.rdbuf();
      T.sizes = texlib_parse_sizes(ss.str());
      continue;
    }
    // 미리보기
    bool used = false;
    for (auto& [id, t] : T.preview_tickets)
      if (t == d.ticket) {
        t = 0;
        used = true;
        if (d.ok) break;
        // previews/<id>.jpg가 없으면 바탕색 그림으로 한 번 더 (그 그림은 재질 받기에도 쓰인다)
        auto e = T.by_id.find(id);
        const bool was_preview = d.dest.ends_with("preview.jpg");
        if (was_preview && e != T.by_id.end()) {
          T.previews_missing = true;
          const TexlibEntry& en = T.entries[e->second];
          t = T.dl.start(T.base + en.base, s8(u8(texlib_cache(I)) / u8(en.base)));
        } else {
          T.preview_errors[id] = d.error;
        }
        break;
      }
    if (used) continue;
    // 재질 받기
    for (auto it = T.fetches.begin(); it != T.fetches.end(); ++it) {
      Impl::Texlib::Fetch& f = it->second;
      if (!f.tickets.erase(d.ticket)) continue;
      if (!d.ok && f.error.empty()) f.error = d.error;
      if (f.tickets.empty()) {
        const std::string id = it->first;
        const std::string error = f.error;
        T.fetches.erase(it);
        std::string why;
        Json r = error.empty() ? texlib_build(I, id, &why) : Json();
        if (!error.empty() || !r.is_obj()) {
          notify("warn", "재질을 받지 못함 (" + id + "): " + (error.empty() ? why : error), "texlib");
        } else {
          T.recent.push_back(id);
          if (T.recent.size() > 20) T.recent.erase(T.recent.begin());
          notify("info", "재질을 받음: " + r.str("name"), "texlib");
        }
      }
      break;
    }
  }
}

void Editor::Impl::register_texlib_commands() {
  Editor& E = ed;
  texlib = std::make_shared<Texlib>();
  Texlib& T = *texlib;

  auto load_catalog = [this, &T] {
    if (T.state == Texlib::State::Loading || T.state == Texlib::State::Ready) return;
    if (!Downloader::available()) {
      T.state = Texlib::State::Error;
      T.error = "이 컴퓨터에서 curl 프로그램을 찾지 못해 내려받을 수 없음";
      return;
    }
    T.state = Texlib::State::Loading;
    T.error.clear();
    T.index_ticket = T.dl.start(T.base + "material-index.jsonl", s8(u8(texlib_cache(*this)) / "material-index.jsonl"));
  };
  // 캐시에 있으면 그 경로, 없으면 빈 글
  auto cached = [this](const std::string& rel) -> std::string {
    if (rel.empty()) return {};
    std::error_code ec;
    const fs::path p = u8(texlib_cache(*this)) / u8(rel);
    return fs::exists(p, ec) ? s8(p) : std::string();
  };
  auto preview_of = [cached](const TexlibEntry& e) -> std::string {
    if (std::string p = cached(e.id + "/preview.jpg"); !p.empty()) return p;
    return cached(e.base);
  };
  auto made_of = [this, &T](const std::string& id) -> std::string {
    if (auto m = T.made.find(id); m != T.made.end() && material_store().resolve(m->second)) return m->second;
    std::ifstream in(u8(texlib_cache(*this)) / u8(id) / "material.id");
    std::string mid;
    if (in >> mid && material_store().resolve(mid)) {
      T.made[id] = mid;
      return mid;
    }
    return {};
  };
  // 재질을 받을 때 쓰는 파일들
  auto files_of = [](const TexlibEntry& e) {
    std::vector<const std::string*> out;
    static const std::string kNone;
    for (const std::string* rel : {&e.base, &e.normal, e.arm.empty() ? &e.roughness : &e.arm, e.arm.empty() ? &e.ao : &kNone})
      if (!rel->empty()) out.push_back(rel);
    return out;
  };
  // 아직 안 받은 파일의 크기 합. 하나라도 모르면 -1
  auto bytes_left = [&T, cached, files_of](const TexlibEntry& e) -> double {
    double sum = 0;
    for (const std::string* rel : files_of(e)) {
      if (!cached(*rel).empty()) continue;
      const auto it = T.sizes.find(*rel);
      if (it == T.sizes.end()) return -1;
      sum += double(it->second);
    }
    return sum;
  };
  auto state_name = [&T] {
    switch (T.state) {
      case Texlib::State::None: return "none";
      case Texlib::State::Loading: return "loading";
      case Texlib::State::Ready: return "ready";
      default: return "error";
    }
  };

  def("texlib.status",
      "온라인 재질 라이브러리 상태: 주소, 캐시 폴더, 목록 상태, 받는 중인 재질, 최근에 받은 재질과 만든 재질 id",
      R"J({"type":"object","title":"재질 라이브러리 상태","x-readonly":true,"x-group":"texlib","additionalProperties":false,"properties":{}})J",
      [&E, &T, this, state_name, made_of](const Json&) -> Out {
        E.texlib_tick();
        Json r = Json::object();
        r.set("base_url", T.base);
        r.set("cache_dir", texlib_cache(*this));
        r.set("available", Downloader::available());
        r.set("state", state_name());
        r.set("count", double(T.entries.size()));
        if (T.skipped) r.set("skipped", double(T.skipped));
        if (!T.error.empty()) r.set("error", T.error);
        r.set("previews_in_dataset", !T.previews_missing);
        r.set("pending", double(T.dl.pending()));
        Json fetching = Json::array();
        for (auto& [id, f] : T.fetches) fetching.push(id);
        r.set("fetching", std::move(fetching));
        Json recent = Json::array();
        for (const std::string& id : T.recent) {
          Json x = Json::object();
          x.set("id", id);
          x.set("material", made_of(id));
          recent.push(std::move(x));
        }
        r.set("recent", std::move(recent));
        return ok(std::move(r));
      },
      kPlugin);

  def("texlib.configure",
      "재질 라이브러리 주소를 바꾼다 (https:// 또는 file://, 끝은 /). 바꾸면 목록을 다시 받는다. 기본은 kusbeoms/prism-material-library",
      R"J({"type":"object","title":"재질 라이브러리 주소","x-history":false,"x-group":"texlib","additionalProperties":false,"required":["base_url"],
          "properties":{"base_url":{"type":"string","minLength":8,"maxLength":500,"title":"데이터셋 주소 (resolve/main/까지)"}}})J",
      [&T](const Json& a) -> Out {
        const std::string b = a.str("base_url");
        if (!texlib_base_ok(b)) return err("쓸 수 없는 주소 (https:// 또는 file://로 시작하고 /로 끝나야 함): " + b);
        T.base = b;
        T.state = Texlib::State::None;
        T.entries.clear();
        T.by_id.clear();
        T.error.clear();
        T.sizes.clear();
        T.index_ticket = T.sizes_ticket = 0;
        T.previews_missing = false;
        T.preview_tickets.clear();
        T.preview_errors.clear();
        Json r = Json::object();
        r.set("base_url", T.base);
        return ok(std::move(r));
      },
      kPlugin);

  def("texlib.catalog",
      "재질 목록 (찾기·분류·쪽). 처음 부르면 목록을 받기 시작하고 state가 loading이다. 항목마다 id, 이름, 분류, 태그, 출처 페이지, "
      "받아 둔 미리보기 경로(preview), 원본을 받았는지(cached), 앞으로 받을 바이트 수(bytes, 크기를 모르면 없음), 만든 재질 id(material). "
      "sizes_pending이 참이면 크기 표를 받는 중이라 조금 뒤 다시 부르면 bytes가 생긴다",
      R"J({"type":"object","title":"재질 라이브러리 목록","x-history":false,"x-group":"texlib","additionalProperties":false,"properties":{
          "query":{"type":"string","maxLength":120,"title":"찾기 (이름·태그·분류)"},
          "category":{"type":"string","maxLength":120,"title":"분류 (앞부분이 같으면 포함)"},
          "offset":{"type":"integer","minimum":0,"title":"건너뛸 수"},
          "limit":{"type":"integer","minimum":1,"maximum":500,"title":"최대 수 (기본 60)"}}})J",
      [&E, &T, load_catalog, preview_of, made_of, cached, files_of, bytes_left, state_name](const Json& a) -> Out {
        E.texlib_tick();
        load_catalog();
        Json r = Json::object();
        r.set("state", state_name());
        if (!T.error.empty()) r.set("error", T.error);
        if (T.state != Texlib::State::Ready) return ok(std::move(r));
        const std::string q = lower(a.str("query"));
        const std::string cat = a.str("category");
        std::map<std::string, int> cats;
        std::vector<const TexlibEntry*> hits;
        for (const TexlibEntry& e : T.entries) {
          ++cats[top_category(e.category)];
          if (!cat.empty() && !e.category.starts_with(cat)) continue;
          if (!q.empty()) {
            std::string hay = lower(e.id + " " + e.name + " " + e.category);
            for (const std::string& t : e.tags) hay += " " + lower(t);
            if (hay.find(q) == std::string::npos) continue;
          }
          hits.push_back(&e);
        }
        Json categories = Json::array();
        for (auto& [name, n] : cats) {
          Json c = Json::object();
          c.set("name", name);
          c.set("count", double(n));
          categories.push(std::move(c));
        }
        r.set("categories", std::move(categories));
        r.set("total", double(hits.size()));
        r.set("sizes_pending", T.sizes_ticket != 0);
        const size_t off = size_t(a.num("offset", 0)), lim = size_t(a.num("limit", 60));
        Json items = Json::array();
        for (size_t i = off; i < hits.size() && i < off + lim; ++i) {
          const TexlibEntry& e = *hits[i];
          Json x = Json::object();
          x.set("id", e.id);
          x.set("name", e.name);
          x.set("category", e.category);
          Json tags = Json::array();
          for (const std::string& t : e.tags) tags.push(t);
          x.set("tags", std::move(tags));
          x.set("source", e.source);
          x.set("preview", preview_of(e));
          bool have = true;
          for (const std::string* rel : files_of(e)) have = have && !cached(*rel).empty();
          x.set("cached", have);
          if (const double b = bytes_left(e); b >= 0) x.set("bytes", b);
          x.set("material", made_of(e.id));
          x.set("fetching", T.fetches.count(e.id) > 0);
          items.push(std::move(x));
        }
        r.set("items", std::move(items));
        return ok(std::move(r));
      },
      kPlugin);

  def("texlib.preview",
      "재질 미리보기 그림을 받는다 (데이터셋의 previews/<id>.jpg, 없으면 바탕색 그림). 이미 받은 것의 경로를 ready에 준다. "
      "data가 참이면 경로 대신 화면에 바로 쓰는 그림 데이터 주소를 준다. 받지 못한 것은 failed에 넣고, 나머지는 조금 뒤 같은 id로 다시 부른다",
      R"J({"type":"object","title":"재질 미리보기 받기","x-history":false,"x-group":"texlib","additionalProperties":false,"required":["ids"],
          "properties":{"ids":{"type":"array","maxItems":200,"items":{"type":"string","maxLength":120},"title":"재질 id들"},
                        "data":{"type":"boolean","default":false,"title":"그림 데이터 주소로 받기"}}})J",
      [this, &E, &T, preview_of](const Json& a) -> Out {
        E.texlib_tick();
        if (T.state != Texlib::State::Ready) return err("목록이 아직 없음 (texlib.catalog를 먼저)");
        const bool data = a.flag("data", false);
        previews.begin();
        Json ready = Json::object(), failed = Json::array();
        int queued = 0;
        for (const Json& j : a["ids"].arr()) {
          if (!j.is_str()) continue;
          auto e = T.by_id.find(j.as_str());
          if (e == T.by_id.end()) continue;
          const TexlibEntry& en = T.entries[e->second];
          if (std::string p = preview_of(en); !p.empty()) {
            if (!data) {
              ready.set(en.id, p);
              continue;
            }
            ImagePreviewer::Want want;
            want.path = p;
            std::string url;
            const auto s = previews.get(want, &url);
            if (s == ImagePreviewer::State::Ready) ready.set(en.id, url);
            if (s == ImagePreviewer::State::Failed) failed.push(en.id);
            continue;
          }
          if (T.preview_errors.count(en.id)) {
            failed.push(en.id);
            continue;
          }
          if (T.preview_tickets.count(en.id)) continue;
          const fs::path cache = u8(texlib_cache(*this));
          T.preview_tickets[en.id] = T.previews_missing
                                         ? T.dl.start(T.base + en.base, s8(cache / u8(en.base)))
                                         : T.dl.start(T.base + "previews/" + en.id + ".jpg", s8(cache / u8(en.id) / "preview.jpg"));
          ++queued;
        }
        Json r = Json::object();
        r.set("ready", std::move(ready));
        r.set("failed", std::move(failed));
        r.set("queued", double(queued));
        return ok(std::move(r));
      },
      kPlugin);

  def("texlib.fetch",
      "재질 원본(바탕색·법선·ARM 그림)을 받아 캐시에 두고 재질(.pmat)을 만든다. 이미 받았으면 바로 재질 id를 준다(state ready). "
      "아니면 state downloading: 다 받으면 재질이 생기고 알림이 뜬다 (texlib.status의 recent나 texlib.catalog의 material로 확인)",
      R"J({"type":"object","title":"재질 받기","x-history":false,"x-group":"texlib","additionalProperties":false,"required":["id"],
          "properties":{"id":{"type":"string","minLength":1,"maxLength":120,"title":"재질 id"}}})J",
      [this, &E, &T, cached, files_of](const Json& a) -> Out {
        E.texlib_tick();
        if (T.state != Texlib::State::Ready) return err("목록이 아직 없음 (texlib.catalog를 먼저)");
        const std::string id = a.str("id");
        auto e = T.by_id.find(id);
        if (e == T.by_id.end()) return err("목록에 없는 재질: " + id);
        const TexlibEntry& en = T.entries[e->second];
        Json r = Json::object();
        r.set("id", id);
        if (T.fetches.count(id)) {
          r.set("state", "downloading");
          return ok(std::move(r));
        }
        Texlib::Fetch f;
        const fs::path cache = u8(texlib_cache(*this));
        for (const std::string* rel : files_of(en))
          if (cached(*rel).empty()) f.tickets.insert(T.dl.start(T.base + *rel, s8(cache / u8(*rel))));
        if (f.tickets.empty()) {
          std::string why;
          Json b = texlib_build(*this, id, &why);
          if (!b.is_obj()) return err(why);
          r.set("state", "ready");
          r.set("material", b["material"]);
          r.set("name", b["name"]);
          return ok(std::move(r));
        }
        T.fetches[id] = std::move(f);
        r.set("state", "downloading");
        return ok(std::move(r));
      },
      kPlugin);
}

}  // namespace prism::editor
