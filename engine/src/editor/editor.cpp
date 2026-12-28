#include "prism/editor/editor.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <sstream>

#include "editor_impl.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/prefab.hpp"

namespace prism::editor {

bool HistoryEntry::empty() const {
  if (!states.empty()) return false;
  for (auto& s : scenes)
    if (s.whole || s.roots || !s.before.empty()) return false;
  return true;
}

// --- 기록기: 씬이 바뀌기 직전 상태를 열린 기록에 남긴다 ---

void Editor::Impl::Recorder::touch_node(Scene& scene, NodeId id) {
  if (ed.applying_ || !ed.txn_) return;
  SceneDelta& d = ed.impl_->delta_for(scene.name());
  if (d.whole) return;
  if (!d.before.count(id)) d.before.emplace(id, scene.node_json(id));
}

void Editor::Impl::Recorder::touch_roots(Scene& scene) {
  if (ed.applying_ || !ed.txn_) return;
  SceneDelta& d = ed.impl_->delta_for(scene.name());
  if (d.whole || d.roots) return;
  d.roots = true;
  d.roots_before = scene.roots();
}

SceneDelta& Editor::Impl::delta_for(const std::string& scene) {
  for (auto& d : ed.txn_->scenes)
    if (d.scene == scene) return d;
  ed.txn_->scenes.push_back({});
  ed.txn_->scenes.back().scene = scene;
  return ed.txn_->scenes.back();
}

// 기록을 닫는다: 지금 상태를 after로 적고, 안 바뀐 것은 뺀다.
void Editor::Impl::close(HistoryEntry& e) {
  for (auto& d : e.scenes) {
    Scene* sc = ed.scene(d.scene);
    if (d.whole) {
      d.whole_after = sc ? sc->to_json() : Json(nullptr);
      continue;
    }
    if (!sc) continue;
    for (auto it = d.before.begin(); it != d.before.end();) {
      Json now = sc->node_json(it->first);
      if (now == it->second) {
        it = d.before.erase(it);
        continue;
      }
      d.after[it->first] = std::move(now);
      ++it;
    }
    if (d.roots) {
      d.roots_after = sc->roots();
      if (d.roots_after == d.roots_before) d.roots = false;
    }
  }
  std::erase_if(e.scenes, [](const SceneDelta& d) { return !d.whole && !d.roots && d.before.empty(); });
  e.nodes.clear();
  for (auto& d : e.scenes) {
    if (d.scene != ed.active_ || d.whole) continue;
    for (auto& [id, after] : d.after)
      if (!after.is_null()) e.nodes.push_back(id);
  }
}

Editor::Editor(Kernel& kernel) : kernel_(kernel), impl_(std::make_unique<Impl>(*this)) {
  shaders_ = std::make_unique<ShaderLive>();
  shaders_->on_event = [this](const std::string& level, const std::string& message) { notify(level, message, "shader"); };
  settings_ = schema_defaults(settings_schema());
  settings_.set("keymap", Json::object());
  auto main = std::make_unique<Scene>("씬 1");
  main->set_recorder(&impl_->recorder);
  scene_order_.push_back(main->name());
  active_ = main->name();
  scenes_.emplace(main->name(), std::move(main));
  impl_->register_builtin_components();
  impl_->register_commands();
  kernel_.set_router([this](std::string_view n, std::string_view a, std::string_view o) { return call(n, a, o); });
}

Editor::~Editor() {
  impl_->on_exit();
  kernel_.set_router(nullptr);
  kernel_.commands().remove_plugin("prism.anim");
  kernel_.commands().remove_plugin("prism.audio");
  kernel_.commands().remove_plugin("prism.nav");
  kernel_.commands().remove_plugin("prism.texlib");
  kernel_.commands().remove_plugin("prism.editor");
}

double Editor::now() const {
  if (clock_) return clock_();
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// --- 명령 정보 ---

namespace {
CommandMeta parse_meta(const CommandInfo& info) {
  CommandMeta m;
  m.name = info.name;
  m.description = info.description;
  m.plugin = info.plugin;
  m.schema = Json::valid(info.schema_json) ? Json::parse(info.schema_json) : Json::object();
  const Json& s = m.schema;
  m.title = s.str("title", info.name);
  m.group = s.str("x-group", info.name.substr(0, info.name.find('.')));
  m.readonly = s.flag("x-readonly", false);
  m.history = s.flag("x-history", true);
  m.merge = s.flag("x-merge", false);
  m.human_only = s.flag("x-human-only", false);
  m.irreversible = s.str("x-irreversible");
  if (const Json& u = s["x-undo"]; u.is_obj()) {
    m.undo_read = u.str("read");
    m.undo_write = u.str("write");
  }
  if (const Json& c = s["x-context"]; c.is_arr())
    for (auto& x : c.arr())
      if (x.is_str()) m.context.push_back(x.as_str());
  return m;
}
}  // namespace

std::optional<CommandMeta> Editor::meta(std::string_view name) const {
  CommandInfo info;
  if (!kernel_.commands().info(name, info)) return std::nullopt;
  return parse_meta(info);
}

std::vector<CommandMeta> Editor::commands() const {
  std::vector<CommandMeta> out;
  for (auto& info : kernel_.commands().list()) out.push_back(parse_meta(info));
  return out;
}

// --- 호출 ---

CommandResult Editor::call(std::string_view name, std::string_view args, std::string_view origin) {
  return call_gated(name, args, origin, true);
}

Json Editor::run(std::string_view name, const Json& args, std::string_view origin, std::string* error) {
  CommandResult r = call(name, args.stringify(), origin);
  if (!r.ok) {
    if (error) *error = r.error;
    return nullptr;
  }
  if (error) error->clear();
  return Json::valid(r.json) ? Json::parse(r.json) : Json(nullptr);
}

bool Editor::preview(std::string_view name, const Json& args, std::string* error) {
  const auto m = meta(name);
  std::string why;
  if (!m) why = "알 수 없는 명령: " + std::string(name);
  else if (!m->schema.flag("x-preview", false)) why = "미리 볼 수 없는 명령: " + m->name;
  else if (const auto issues = check_schema(m->schema, args); !issues.empty()) why = "인자 오류: " + issues_text(issues);
  if (why.empty()) {
    previewing_ = true;
    const CommandResult r = kernel_.commands().call(name, args.stringify());
    previewing_ = false;
    why = r.error;
  }
  if (error) *error = why;
  return why.empty();
}

void Editor::preview_end() { city_model().end_live(); }

namespace {
CommandResult fail(std::string why) { return {false, "", std::move(why)}; }

NodeId node_of(const Json& a) {
  if (a["id"].is_num()) return NodeId(a["id"].as_num());
  if (const Json& ids = a["ids"]; ids.is_arr() && !ids.arr().empty() && ids.arr()[0].is_num())
    return NodeId(ids.arr()[0].as_num());
  return 0;
}
}  // namespace

CommandResult Editor::call_gated(std::string_view name, std::string_view args, std::string_view origin, bool gate) {
  auto m = meta(name);
  if (!m) return fail("알 수 없는 명령: " + std::string(name));
  const Commands::Scope scope(kernel_.commands(), m->name);  // 되돌리기 읽기와 규칙까지 잰다
  const bool from_mcp = origin == "mcp";
  if (gate && from_mcp) {
    ++mcp_.calls;
    if (!mcp_.enabled) return fail("MCP가 꺼져 있음. 에디터의 MCP 패널에서 켤 수 있음");
    if (m->human_only) return fail(m->name + ": 사람만 부를 수 있는 명령");
    if (mcp_.readonly && !m->readonly) return fail("MCP 읽기 전용 모드라 상태를 바꾸는 명령은 막혀 있음 (" + m->name + ")");
  }
  const std::string text = args.empty() ? std::string("{}") : std::string(args);
  if (!Json::valid(text)) return fail("인자가 올바른 JSON이 아님");
  Json a = Json::parse(text);
  if (!a.is_obj()) return fail("인자는 JSON 객체여야 함");
  if (auto issues = check_schema(m->schema, a); !issues.empty()) {
    CommandResult r = fail("인자 오류: " + issues_text(issues));
    notify("error", m->title + ": " + r.error, m->name, node_of(a));
    return r;
  }
  if (!m->irreversible.empty() && !a.flag("confirm", false))
    return fail("되돌릴 수 없는 명령: " + m->irreversible + ". 알린 뒤 confirm: true를 넣어 다시 부름");
  if (gate && from_mcp && mcp_.approval && !m->readonly) {
    PendingCall p{++pending_seq_, m->name, text, now()};
    pending_.push_back(p);
    notify("info", "AI가 '" + m->title + "'을(를) 하려고 함. 확인을 기다림", m->name, node_of(a));
    return {true,
            "{\"pending\":" + std::to_string(p.id) +
                ",\"message\":\"사람이 에디터에서 확인하면 적용된다. mcp.pending으로 상태를 볼 수 있다\"}",
            ""};
  }
  return execute(*m, text, origin);
}

CommandResult Editor::execute(const CommandMeta& m, std::string_view args, std::string_view origin) {
  const bool record = !m.readonly && m.history && !applying_;
  if (!record) {
    CommandResult r = kernel_.commands().call(m.name, args);
    if (r.ok && !m.readonly && (m.group == "asset" || m.group == "material")) touch_assets();
    if (!r.ok && !m.readonly) notify("error", m.title + ": " + r.error, m.name, node_of(Json::parse(args)));
    return r;
  }
  begin_txn(m.name, origin);
  Json before;
  if (!m.undo_read.empty()) {
    CommandResult b = kernel_.commands().call(m.undo_read, "{}");
    if (b.ok && Json::valid(b.json)) before = Json::parse(b.json);
  }
  CommandResult r = kernel_.commands().call(m.name, args);
  if (r.ok && depth_ == 1) impl_->run_rules();  // 오토 레이아웃·배열을 같은 되돌리기 칸 안에서 다시 맞춘다
  if (r.ok && !m.undo_read.empty() && !m.undo_write.empty() && txn_) {
    CommandResult a = kernel_.commands().call(m.undo_read, "{}");
    Json after = a.ok && Json::valid(a.json) ? Json::parse(a.json) : Json(nullptr);
    if (!(after == before)) txn_->states.push_back({m.undo_write, before, after});
  }
  if (r.ok && txn_) {
    // 묶음 안의 명령이 모두 같은 설정이면 그 묶음도 이어 붙일 수 있다
    std::string key;
    if (m.merge) {
      const Json a = Json::parse(args);
      std::set<std::string> names;
      if (a.is_obj())
        for (auto& [k, v] : a.obj()) names.insert(k);
      key = m.name;
      for (auto& n : names) key += " " + n;
    }
    if (txn_->merge_calls++ == 0) txn_->merge_key = std::move(key);
    else if (txn_->merge_key != key) txn_->merge_key.clear();
  }
  if (!r.ok) notify("error", m.title + ": " + r.error, m.name, node_of(Json::parse(args)));
  // 바깥 명령이 나중에 이름을 붙이므로 마지막 이름이 남는다. 묶음은 묶음 이름을 지킨다.
  if (txn_ && !pending_label_.empty() && (group_depth_ == 0 || txn_->label.empty())) txn_->label = pending_label_;
  pending_label_.clear();
  end_txn(r.ok);
  return r;
}

void Editor::begin_txn(std::string_view command, std::string_view origin) {
  ++depth_;
  if (!txn_) {
    txn_.emplace();
    txn_->command = std::string(command);
    txn_->origin = std::string(origin);
    txn_->time = now();
  }
}

void Editor::end_txn(bool ok) {
  --depth_;
  if (depth_ > 0 || group_depth_ > 0 || !txn_) return;
  HistoryEntry e = std::move(*txn_);
  txn_.reset();
  if (!ok) {
    // 실패한 명령이 반쯤 바꾼 것을 되돌린다.
    impl_->close(e);
    apply(e, false);
    return;
  }
  finalize(std::move(e));
}

namespace {
// 같은 상태를 이어서 바꾼 것은 처음과 끝만 남긴다
void collapse_states(std::vector<StateDelta>& states) {
  std::vector<StateDelta> out;
  for (auto& s : states) {
    if (!out.empty() && out.back().write == s.write) out.back().after = std::move(s.after);
    else out.push_back(std::move(s));
  }
  states = std::move(out);
}
}  // namespace

// 바로 앞 기록과 같은 설정을 이어서 바꾼 것이면 그 기록에 합친다. AI가 바꾼 것은 하나씩 되돌릴 수 있게 합치지 않고,
// 저장한 자리를 넘거나 되돌린 뒤이면 새 기록으로 둔다.
bool Editor::merge_into_last(HistoryEntry& e) {
  constexpr double kMergeSeconds = 10;
  if (e.merge_key.empty() || e.origin == "mcp" || pos_ == 0 || pos_ != history_.size()) return false;
  HistoryEntry& last = history_.back();
  if (last.merge_key != e.merge_key || last.origin != e.origin || last.seq == saved_seq_ || e.time - last.time > kMergeSeconds) return false;
  const auto scenes_changed = [](const HistoryEntry& h) {
    return std::any_of(h.scenes.begin(), h.scenes.end(), [](const SceneDelta& d) { return d.whole || d.roots || !d.before.empty(); });
  };
  if (scenes_changed(e) || scenes_changed(last)) return false;
  for (auto& s : e.states) last.states.push_back(std::move(s));
  collapse_states(last.states);
  last.time = e.time;
  if (std::all_of(last.states.begin(), last.states.end(), [](const StateDelta& s) { return s.before == s.after; })) {
    history_.pop_back();  // 처음 값으로 돌아왔다
    pos_ = history_.size();
  } else {
    last.seq = ++seq_;
  }
  return true;
}

void Editor::finalize(HistoryEntry e) {
  impl_->close(e);
  if (e.empty()) return;
  if (!e.merge_key.empty()) collapse_states(e.states);
  if (merge_into_last(e)) return;
  e.seq = ++seq_;
  if (e.label.empty()) {
    auto m = meta(e.command);
    e.label = m ? m->title : e.command;
    if (e.nodes.size() > 1) e.label += " (노드 " + std::to_string(e.nodes.size()) + "개)";
  }
  if (e.origin == "mcp")
    for (NodeId id : e.nodes) ai_touched_[id] = {now(), active_};
  history_.resize(pos_);
  history_.push_back(std::move(e));
  pos_ = history_.size();
  constexpr size_t kMax = 500;
  if (history_.size() > kMax) {
    history_.erase(history_.begin());
    --pos_;
  }
}

void Editor::apply(const HistoryEntry& e, bool forward) {
  applying_ = true;
  auto one = [&](const SceneDelta& d) {
    if (d.whole) {
      const Json& target = forward ? d.whole_after : d.whole_before;
      impl_->replace_scene(d.scene, target);
      // 연 파일의 씬이 이어받은 빈 씬으로 돌아가면 그 파일과의 연결도 끊는다 (저장이 빈 씬으로 덮어쓰지 않게)
      if (!d.whole_before.is_null() && !d.whole_after.is_null()) impl_->files.erase(d.scene);
      return;
    }
    Scene* sc = scene(d.scene);
    if (!sc) return;
    const auto& nodes = forward ? d.after : d.before;
    for (auto& [id, j] : nodes) {
      if (j.is_null()) sc->raw_erase(id);
      else sc->raw_put(j);
    }
    if (d.roots) sc->raw_set_roots(forward ? d.roots_after : d.roots_before);
    // 플레이 중에는 기록 밖에서 스크립트가 노드를 만들고 지운다: 기록에 적힌 자식 목록이 지금과 다를 수 있다
    if (play_data_ && !play_data_->stopping && d.scene == play_info_.scene) sc->relink();
  };
  if (forward) {
    for (auto& d : e.scenes) one(d);
    for (auto& s : e.states) kernel_.commands().call(s.write, s.after.stringify());
  } else {
    for (auto it = e.scenes.rbegin(); it != e.scenes.rend(); ++it) one(*it);
    for (auto it = e.states.rbegin(); it != e.states.rend(); ++it) kernel_.commands().call(it->write, it->before.stringify());
  }
  applying_ = false;
  prune_selection();
}

bool Editor::undo() {
  while (group_depth_ > 0) group_end();
  if (pos_ == 0) return false;
  apply(history_[pos_ - 1], false);
  --pos_;
  return true;
}

bool Editor::redo() {
  while (group_depth_ > 0) group_end();
  if (pos_ >= history_.size()) return false;
  apply(history_[pos_], true);
  ++pos_;
  return true;
}

bool Editor::jump(long index) {
  const long target = index + 1;
  if (target < 0 || target > long(history_.size())) return false;
  while (long(pos_) > target) undo();
  while (long(pos_) < target) redo();
  return true;
}

void Editor::group_begin(std::string label, std::string origin) {
  if (group_depth_++ == 0 && depth_ == 0) {
    txn_.emplace();
    txn_->command = "edit.group";
    txn_->origin = std::move(origin);
    txn_->time = now();
    txn_->label = std::move(label);
  }
}

void Editor::group_end() {
  if (group_depth_ == 0) return;
  if (--group_depth_ > 0 || depth_ > 0 || !txn_) return;
  HistoryEntry e = std::move(*txn_);
  txn_.reset();
  finalize(std::move(e));
}

void Editor::group_cancel() {
  if (group_depth_ == 0) return;
  if (--group_depth_ > 0 || depth_ > 0 || !txn_) return;
  HistoryEntry e = std::move(*txn_);
  txn_.reset();
  impl_->close(e);
  apply(e, false);
}

bool Editor::dirty() const {
  const uint64_t cur = pos_ == 0 ? 0 : history_[pos_ - 1].seq;
  return cur != saved_seq_;
}

void Editor::mark_saved() { saved_seq_ = pos_ == 0 ? 0 : history_[pos_ - 1].seq; }

// --- 씬 ---

Scene& Editor::scene() { return *scenes_.find(active_)->second; }

Scene* Editor::scene(std::string_view name) {
  auto it = scenes_.find(name);
  return it == scenes_.end() ? nullptr : it->second.get();
}

void Editor::set_selection(std::vector<NodeId> ids) {
  selection_.clear();
  city_selected_ = false;
  for (NodeId id : ids)
    if (scene().has(id) && std::find(selection_.begin(), selection_.end(), id) == selection_.end())
      selection_.push_back(id);
}

bool Editor::city_selected() { return city_selected_ && scene().city().is_obj(); }

void Editor::select_city(bool on) {
  if (on) selection_.clear();
  city_selected_ = on && scene().city().is_obj();
}

void Editor::prune_selection() {
  if (city_selected_ && !scene().city().is_obj()) city_selected_ = false;
  std::erase_if(selection_, [this](NodeId id) { return !scene().has(id); });
}

// --- 알림 ---

void Editor::notify(std::string level, std::string message, std::string source, NodeId node) {
  LogEntry e{++log_seq_, now(), std::move(level), std::move(message), std::move(source), node, active_};
  log_.push_back(std::move(e));
  while (log_.size() > 500) log_.pop_front();
}

// --- 컴포넌트 ---

bool Editor::add_component_type(ComponentType type) {
  if (type.name.empty() || component_types_.count(type.name)) return false;
  std::string key = type.name;
  component_types_.emplace(std::move(key), std::move(type));
  return true;
}

uint64_t Editor::asset_revision() const {
  return asset_changes_ + mesh_store().changes() + prefab_store().changes() + material_store().changes();
}

uint64_t Editor::triangles_of(const Json& c) {
  const Json& mesh = c["mesh"];
  if (!mesh.is_obj()) return 0;
  const std::string shape = mesh.str("shape", "box");
  if (shape == "box") return 12;
  if (shape == "plane") return 2;
  if (shape == "sphere") return 2u * 24u * 16u;
  if (shape == "cylinder") return 24u * 4u;
  if (shape == "cone") return 24u * 2u;
  return 0;
}

// --- 단축키 ---

std::string Editor::normalize_key(std::string_view key) {
  bool ctrl = false, alt = false, shift = false;
  std::string main;
  size_t start = 0;
  std::vector<std::string> parts;
  for (size_t i = 0; i <= key.size(); ++i) {
    if (i == key.size() || (key[i] == '+' && i > start)) {
      parts.emplace_back(key.substr(start, i - start));
      start = i + 1;
    }
  }
  if (parts.empty()) return {};
  for (size_t i = 0; i + 1 < parts.size(); ++i) {
    std::string p = parts[i];
    std::transform(p.begin(), p.end(), p.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (p == "ctrl" || p == "cmd" || p == "mod" || p == "control" || p == "command") ctrl = true;
    else if (p == "alt" || p == "option" || p == "opt") alt = true;
    else if (p == "shift") shift = true;
    else return {};
  }
  std::string k = parts.back();
  if (k.empty()) return {};
  static const char* kNames[] = {"Delete", "Backspace", "Enter", "Escape", "Tab", "Space", "Up", "Down", "Left",
                                 "Right", "Home", "End", "PageUp", "PageDown", "Insert"};
  if (k.size() == 1) {
    const unsigned char c = static_cast<unsigned char>(k[0]);
    if (std::isalpha(c)) main = char(std::toupper(c));
    else if (std::isdigit(c) || std::string_view("/[],.=-`;'\\").find(char(c)) != std::string_view::npos) main = k;
    else return {};
  } else if ((k[0] == 'F' || k[0] == 'f') && k.size() <= 3 && std::all_of(k.begin() + 1, k.end(), ::isdigit)) {
    const int n = std::stoi(k.substr(1));
    if (n < 1 || n > 12) return {};
    main = "F" + std::to_string(n);
  } else {
    std::string lower = k;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (lower == "del") lower = "delete";
    if (lower == "esc") lower = "escape";
    if (lower == "return") lower = "enter";
    for (const char* n : kNames) {
      std::string ln = n;
      std::transform(ln.begin(), ln.end(), ln.begin(), [](unsigned char c) { return char(std::tolower(c)); });
      if (ln == lower) main = n;
    }
    if (main.empty()) return {};
  }
  std::string out;
  if (ctrl) out += "Ctrl+";
  if (alt) out += "Alt+";
  if (shift) out += "Shift+";
  return out + main;
}

std::map<std::string, std::vector<std::string>> Editor::keymap() const {
  auto map = impl_->default_keys;
  if (const Json& o = settings_["keymap"]; o.is_obj()) {
    for (auto& [cmd, keys] : o.obj()) {
      std::vector<std::string> v;
      if (keys.is_arr())
        for (auto& k : keys.arr())
          if (k.is_str() && !normalize_key(k.as_str()).empty()) v.push_back(normalize_key(k.as_str()));
      if (v.empty()) map.erase(cmd);
      else map[cmd] = std::move(v);
    }
  }
  return map;
}

void Editor::set_default_keys(std::string command, std::vector<std::string> keys) {
  std::vector<std::string> v;
  for (auto& k : keys)
    if (auto n = normalize_key(k); !n.empty()) v.push_back(std::move(n));
  if (v.empty()) impl_->default_keys.erase(command);
  else impl_->default_keys[std::move(command)] = std::move(v);
}

std::vector<std::string> Editor::keys_for(std::string_view command) const {
  auto map = keymap();
  auto it = map.find(std::string(command));
  return it == map.end() ? std::vector<std::string>{} : it->second;
}

std::string Editor::command_for_key(std::string_view key) const {
  const std::string k = normalize_key(key);
  if (k.empty()) return {};
  for (auto& [cmd, keys] : keymap())
    if (std::find(keys.begin(), keys.end(), k) != keys.end()) return cmd;
  return {};
}

// --- MCP ---

CommandResult Editor::approve(uint64_t id) {
  auto it = std::find_if(pending_.begin(), pending_.end(), [id](const PendingCall& p) { return p.id == id; });
  if (it == pending_.end()) return fail("기다리는 AI 요청이 아님: " + std::to_string(id));
  PendingCall p = *it;
  pending_.erase(it);
  CommandResult r = call_gated(p.command, p.args, "mcp", false);
  notify(r.ok ? "info" : "error", (r.ok ? "AI 요청 적용: " : "AI 요청 실패: ") + p.command + (r.ok ? "" : " (" + r.error + ")"),
         p.command);
  return r;
}

bool Editor::reject(uint64_t id) {
  auto it = std::find_if(pending_.begin(), pending_.end(), [id](const PendingCall& p) { return p.id == id; });
  if (it == pending_.end()) return false;
  notify("info", "AI 요청 거절: " + it->command, it->command);
  pending_.erase(it);
  return true;
}

std::vector<std::pair<NodeId, double>> Editor::ai_activity(double seconds) const {
  std::vector<std::pair<NodeId, double>> out;
  const double t = now();
  auto it = scenes_.find(active_);
  for (auto& [id, when] : ai_touched_) {
    const double ago = t - when.first;
    if (ago <= seconds && when.second == active_ && it != scenes_.end() && it->second->has(id)) out.push_back({id, ago});
  }
  return out;
}

// --- 상태 표시 ---

void Editor::record_frame(double ms) {
  if (!(ms >= 0) || ms > 1e6) return;
  view_.frame_ms = ms;
  frames_.push_back(ms);
  while (frames_.size() > kFrameHistory) frames_.pop_front();
  ++rate_sum_.fps;
  rate_sum_.frame_ms += ms;
  if (rate_sum_.frame_ms < 500.0) return;
  const double n = rate_sum_.fps;
  rate_ = {1000.0 * n / rate_sum_.frame_ms, rate_sum_.frame_ms / n, rate_sum_.cpu_ms / n};
  rate_sum_ = {};
}

void Editor::record_cpu(double ms) {
  if (ms >= 0 && ms <= 1e6) rate_sum_.cpu_ms += ms;
}

bool Editor::set_uncapped(bool on) {
  if (on && !can_uncap) return false;
  if (on != uncapped_) rate_ = rate_sum_ = {};  // 앞의 빠르기와 섞이지 않게 새로 잰다
  uncapped_ = on;
  return true;
}

double Editor::frame_budget_ms() const { return settings_.num("frame_budget_ms", 1000.0 / 60.0); }

Json Editor::status() const {
  Json s = Json::object();
  const Scene& sc = *scenes_.find(active_)->second;
  uint64_t tris = view_.extra_triangles;
  for (auto& [id, n] : sc.nodes()) tris += triangles_of(n.components);
  s.set("scene", active_);
  s.set("selection", double(selection_.size()));
  s.set("nodes", double(sc.size()));
  s.set("triangles", double(tris));
  Json cell = Json::array();
  if (world_.active()) {
    cell.push(double(world_.origin().first));
    cell.push(double(world_.origin().second));
  } else {
    cell.push(view_.cell_x);
    cell.push(view_.cell_z);
  }
  s.set("cell", std::move(cell));
  const double prec = world_.precision_mm();
  s.set("precision_mm", std::round(prec * 1000.0) / 1000.0);
  s.set("precision_warn", prec > World::kPrecisionWarnMm);
  s.set("frame_ms", std::round(view_.frame_ms * 100.0) / 100.0);
  s.set("fps", view_.frame_ms > 0 ? std::round(1000.0 / view_.frame_ms) : 0.0);
  s.set("draws", double(view_.draw_calls));
  s.set("shader_errors", shaders_->any_error());
  s.set("dirty", dirty());
  s.set("saved", dirty() ? "저장 안 됨" : "저장됨");
  Json h = Json::object();
  h.set("undo", double(pos_));
  h.set("redo", double(history_.size() - pos_));
  s.set("history", std::move(h));
  Json m = Json::object();
  m.set("enabled", mcp_.enabled);
  m.set("readonly", mcp_.readonly);
  m.set("approval", mcp_.approval);
  m.set("pending", double(pending_.size()));
  s.set("mcp", std::move(m));
  size_t warns = 0, errors = 0;
  for (auto& e : log_) {
    if (e.level == "warn") ++warns;
    if (e.level == "error") ++errors;
  }
  s.set("warnings", double(warns));
  s.set("errors", double(errors));
  return s;
}

// --- 설정 ---

const Json& Editor::settings_schema() {
  static const Json s = Json::parse(R"J({
    "type": "object",
    "additionalProperties": false,
    "properties": {
      "units": {"type": "string", "enum": ["m", "cm", "ft"], "default": "m", "title": "길이 단위"},
      "autosave_minutes": {"type": "integer", "minimum": 0, "maximum": 120, "default": 5,
                           "title": "자동 저장 간격(분, 0이면 끔)"},
      "camera_speed": {"type": "number", "minimum": 0.1, "maximum": 10, "default": 1, "title": "카메라 속도"},
      "view_pointer": {"type": "string", "enum": ["auto", "trackpad", "mouse"], "default": "auto",
                       "title": "3D 뷰 스크롤 장치 (자동으로 가리기, 트랙패드, 마우스 휠)"},
      "trackpad_speed": {"type": "number", "minimum": 0.1, "maximum": 5, "default": 1, "title": "3D 뷰 트랙패드 빠르기"},
      "show_tooltips": {"type": "boolean", "default": true, "title": "툴팁 보이기"},
      "import_ask": {"type": "boolean", "default": true, "title": "파일을 끌어 놓으면 가져오기 설정을 먼저 묻기"},
      "ui_scale": {"type": "number", "minimum": 0.5, "maximum": 3, "default": 1, "title": "화면 크기 배율"},
      "snap": {"type": "boolean", "default": false, "title": "스냅 켜기 (Ctrl을 누르는 동안 반대로)"},
      "snap_move": {"type": "number", "minimum": 0, "maximum": 1000, "default": 1, "title": "이동 스냅(m)"},
      "snap_rotate": {"type": "number", "minimum": 0, "maximum": 180, "default": 15, "title": "회전 스냅(도)"},
      "snap_scale": {"type": "number", "minimum": 0, "maximum": 10, "default": 0.1, "title": "크기 스냅"},
      "snap_surface": {"type": "boolean", "default": false, "title": "끌 때 표면에 놓고 법선으로 세우기"},
      "snap_points": {"type": "boolean", "default": false, "title": "다른 물체의 점·모서리·면에 붙이기"},
      "show_colliders": {"type": "boolean", "default": false, "title": "충돌체 선 보이기 (몸체 종류마다 색)"},
      "show_sounds": {"type": "boolean", "default": false, "title": "모든 소리의 범위 보이기 (끄면 고른 소리만)"},
      "show_nav": {"type": "boolean", "default": false, "title": "걸을 수 있는 곳 색으로 보이기"},
      "show_lanes": {"type": "boolean", "default": false, "title": "차로 연결 보이기"},
      "nav_lane_edit": {"type": "boolean", "default": false, "title": "3D 뷰에서 차로 고치기 (누르면 끄고 켜기, 노드에서 노드로 끌면 더하기)"},
      "snap_city": {"type": "boolean", "default": false, "title": "끌어 옮길 때 도로에 붙이기"},
      "city_snap_mode": {"type": "string", "enum": ["any", "center", "lane", "edge", "walk"], "default": "any", "title": "도로 붙이기 방식 (가장 가까운 것, 도로 가운데 선, 차로 가운데, 도로 가장자리, 보도)"},
      "city_road_profile": {"type": "string", "enum": ["2lane", "4lane", "oneway", "alley"], "default": "2lane", "title": "새 도로 단면 (2차선, 4차선, 일방통행, 골목)"},
      "city_paint_use": {"type": "string", "enum": ["residential", "commercial", "office", "industrial", "civic", "park", "nature", "farm", "water"], "default": "commercial", "title": "칠할 구역 쓰임 (주거, 상업, 업무, 공업, 공공, 공원, 자연, 농지, 물)"},
      "city_paint_radius": {"type": "number", "minimum": 1, "maximum": 200, "default": 12, "title": "칠하기 붓 반지름(m)"},
      "terrain_mode": {"type": "string", "enum": ["raise", "lower", "flatten", "smooth", "path", "layer", "foliage", "place"], "default": "raise", "title": "지형 붓"},
      "terrain_layer": {"type": "string", "enum": ["dirt", "grass", "rock", "clear"], "default": "grass", "title": "칠할 땅 층"},
      "terrain_paint_strength": {"type": "number", "minimum": 0, "maximum": 1, "default": 0.6, "title": "땅 층 붓 세기"},
      "terrain_foliage": {"type": "string", "enum": ["grass", "tree"], "default": "grass", "title": "칠할 풀·나무"},
      "terrain_density": {"type": "number", "minimum": 0, "maximum": 100, "default": 40, "title": "풀·나무 밀도 (100m²마다)"},
      "terrain_erase": {"type": "boolean", "default": false, "title": "풀·나무·칠해 놓기 지우개"},
      "place_source": {"type": "string", "enum": ["tree", "bush", "rock", "box", "node"], "default": "tree", "title": "칠해 놓을 것"},
      "place_density": {"type": "number", "minimum": 0.01, "maximum": 100, "default": 4, "title": "칠해 놓기 밀도 (100m²마다)"},
      "place_node": {"type": "integer", "minimum": 0, "default": 0, "title": "칠해 놓을 노드 id"},
      "terrain_radius": {"type": "number", "minimum": 0.5, "maximum": 200, "default": 15, "title": "지형 붓 반경(m)"},
      "terrain_strength": {"type": "number", "minimum": 0, "maximum": 50, "default": 2, "title": "지형 붓 세기 (올리기·내리기는 누르고 있는 1초에 m)"},
      "terrain_width": {"type": "number", "minimum": 0.5, "maximum": 200, "default": 8, "title": "지형 길 폭(m)"},
      "terrain_cut": {"type": "number", "minimum": 0, "maximum": 50, "default": 2, "title": "지형 길 깎는 비탈"},
      "terrain_fill": {"type": "number", "minimum": 0, "maximum": 50, "default": 2, "title": "지형 길 메우는 비탈"},
      "city_parcel_width": {"type": "number", "minimum": 4, "maximum": 200, "default": 20, "title": "필지 폭(m)"},
      "gizmo_space": {"type": "string", "enum": ["world", "local"], "default": "world", "title": "기즈모 방향"},
      "gizmo_pivot": {"type": "string", "enum": ["median", "individual"], "default": "median",
                      "title": "여럿을 돌리고 키울 때 기준 (공통 중심, 각자 피벗)"},
      "select_mode": {"type": "string", "enum": ["object", "group"], "default": "group",
                      "title": "클릭하면 고를 것 (오브젝트, 그룹 전체. 그룹은 더블클릭으로 들어간다)"},
      "theme": {"type": "string", "enum": ["dark", "light", "classic"], "default": "dark",
                "title": "화면 밝기 테마 (어둡게, 밝게, 고전)"},
      "language": {"type": "string", "enum": ["ko", "en"], "default": "ko", "title": "화면 언어 (한국어, English)"},
      "layout": {"type": "string", "default": "편집", "title": "패널 배치", "x-hidden": true},
      "layouts": {"type": "object", "default": {}, "title": "저장한 패널 배치", "x-hidden": true,
                  "additionalProperties": {"type": "object"}},
      "pick_filter": {"type": "string", "enum": ["all", "mesh", "light", "camera", "collider", "sound", "empty"], "default": "all",
                      "title": "고를 대상"},
      "render_profile": {"type": "string", "enum": ["low", "medium", "high", "web"], "default": "high",
                         "title": "그리기 품질 (낮음, 보통, 높음, 웹)"},
      "view_mode": {"type": "string", "enum": ["lit", "unlit", "wireframe", "normals", "lod"], "default": "lit",
                    "title": "보기 방식"},
      "show_cells": {"type": "boolean", "default": false, "title": "셀 경계와 번호 보이기"},
      "world_streaming": {"type": "boolean", "default": true, "title": "카메라 둘레 셀만 올리기 (끄면 모든 셀)"},
      "world_load_radius": {"type": "number", "minimum": 64, "maximum": 100000, "default": 2048, "title": "셀을 올리는 반경(m)"},
      "world_loads_per_frame": {"type": "integer", "minimum": 1, "maximum": 1000, "default": 8, "title": "한 프레임에 올리는 셀 수"},
      "world_lod1": {"type": "number", "minimum": 0, "maximum": 100000, "default": 300, "title": "LOD 1이 되는 거리(m)"},
      "world_lod2": {"type": "number", "minimum": 0, "maximum": 100000, "default": 800, "title": "LOD 2(멀리, 임포스터)가 되는 거리(m)"},
      "world_budget_triangles": {"type": "number", "minimum": 1000, "maximum": 100000000, "default": 2000000, "title": "셀 하나의 폴리곤 예산"},
      "world_budget_mb": {"type": "number", "minimum": 1, "maximum": 100000, "default": 256, "title": "셀 하나의 메모리 예산(MB)"},
      "world_hlod": {"type": "boolean", "default": true, "title": "멀리 있는 셀을 합친 메시로 그리기"},
      "world_hlod_cluster": {"type": "number", "minimum": 0.25, "maximum": 64, "default": 4, "title": "합친 메시 LOD 1 모으기 칸(m)"},
      "world_hlod_grid": {"type": "integer", "minimum": 2, "maximum": 64, "default": 16, "title": "LOD 2 기둥 임포스터 칸 수(한 변)"},
      "culling": {"type": "boolean", "default": true, "title": "컬링: 시야 밖·가려진 것을 그리지 않기"},
      "culling_occlusion": {"type": "boolean", "default": true, "title": "가림 컬링 (건물·큰 상자 뒤에 가려진 것)"},
      "culling_show": {"type": "boolean", "default": false, "title": "컬링이 뺀 것을 색으로 보기 (빨강 시야 밖, 파랑 가려짐)"},
      "play_keep": {"type": "string", "enum": ["ask", "all", "none"], "default": "ask",
                    "title": "플레이를 끝낼 때 바뀐 값: 묻기, 모두 남기기, 모두 버리기"},
      "budget_warn": {"type": "boolean", "default": true, "title": "예산을 넘으면 알리기 (셀 폴리곤·메모리, GPU 메모리)"},
      "memory_budget_textures_mb": {"type": "number", "minimum": 1, "maximum": 1000000, "default": 512, "title": "재질 그림 GPU 메모리 예산(MB)"},
      "memory_budget_geometry_mb": {"type": "number", "minimum": 1, "maximum": 1000000, "default": 512,
                                    "title": "메시 GPU 메모리 예산(MB, 노드·도시·합친 메시)"},
      "world_origin_notice": {"type": "boolean", "default": true, "title": "원점(카메라가 든 셀)이 옮겨지면 알리기"},
      "show_dimensions": {"type": "boolean", "default": true, "title": "고른 것의 크기 보이기"},
      "stats_overlay": {"type": "boolean", "default": false, "title": "3D 뷰 구석에 화면 통계 보이기 (프레임, 그리기 호출, 삼각형)"},
      "frame_budget_ms": {"type": "number", "minimum": 1, "maximum": 1000, "default": 16.7,
                          "title": "프레임 예산(ms). 성능 그래프의 기준선 (16.7이면 60fps)"},
      "view_bookmarks": {"type": "object", "default": {}, "title": "카메라 책갈피 (1~9, Ctrl+숫자로 남김)", "x-hidden": true,
                         "additionalProperties": {"type": "object"}},
      "keymap": {"type": "object", "title": "단축키",
                 "additionalProperties": {"type": "array", "items": {"type": "string"}}}
    }
  })J");
  return s;
}

void Editor::set_settings_path(std::string path) {
  settings_path_ = std::move(path);
  load_settings_file();
}

void Editor::load_settings_file() {
  if (settings_path_.empty()) return;
  std::ifstream in(settings_path_, std::ios::binary);
  if (!in) return;
  std::stringstream ss;
  ss << in.rdbuf();
  const std::string text = ss.str();
  if (!Json::valid(text)) {
    notify("warn", "설정 파일을 읽지 못함(JSON 아님): " + settings_path_, "settings");
    return;
  }
  Json j = Json::parse(text);
  if (!j.is_obj()) return;
  for (auto& [k, v] : j.obj()) {
    Json one = Json::object();
    one.set(k, v);
    if (check_schema(settings_schema(), one).empty()) settings_.set(k, v);
    else notify("warn", "설정 '" + k + "' 값이 맞지 않아 기본값을 씀", "settings");
  }
}

bool Editor::save_settings(std::string* error) const {
  if (settings_path_.empty()) return true;
  std::ofstream out(settings_path_, std::ios::binary | std::ios::trunc);
  if (!out) {
    if (error) *error = "설정 파일을 쓸 수 없음: " + settings_path_;
    return false;
  }
  out << settings_.stringify();
  return bool(out);
}

}  // namespace prism::editor
