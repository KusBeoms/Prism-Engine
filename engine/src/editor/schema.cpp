#include "prism/editor/schema.hpp"

#include <cmath>
#include <cstdio>

namespace prism::editor {
namespace {

std::string type_of(const Json& v) {
  switch (v.type()) {
    case Json::Type::Null: return "null";
    case Json::Type::Bool: return "boolean";
    case Json::Type::Number: return "number";
    case Json::Type::String: return "string";
    case Json::Type::Array: return "array";
    case Json::Type::Object: return "object";
  }
  return "?";
}

const char* korean_type(std::string_view t) {
  if (t == "number") return "숫자";
  if (t == "integer") return "정수";
  if (t == "string") return "문자열";
  if (t == "boolean") return "참·거짓";
  if (t == "array") return "배열";
  if (t == "object") return "객체";
  if (t == "null") return "null";
  return "알 수 없는 형식";
}

bool matches_type(std::string_view t, const Json& v) {
  if (t == "integer") return v.is_num() && std::isfinite(v.as_num()) && std::floor(v.as_num()) == v.as_num();
  if (t == "number") return v.is_num() && std::isfinite(v.as_num());
  return type_of(v) == t;
}

std::string num_text(double d) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%g", d);
  return buf;
}

std::string join_path(const std::string& base, const std::string& key) { return base.empty() ? key : base + "." + key; }

// UTF-8 글자 수
size_t utf8_length(const std::string& s) {
  size_t n = 0;
  for (unsigned char c : s)
    if ((c & 0xC0) != 0x80) ++n;
  return n;
}

void check(const Json& s, const Json& v, const std::string& path, std::vector<SchemaIssue>& out) {
  if (!s.is_obj()) return;
  const size_t before = out.size();
  auto add = [&](std::string reason) { out.push_back({path, std::move(reason)}); };

  if (const Json& t = s["type"]; !t.is_null()) {
    bool ok = false;
    std::string want;
    if (t.is_str()) {
      ok = matches_type(t.as_str(), v);
      want = korean_type(t.as_str());
    } else if (t.is_arr()) {
      for (auto& x : t.arr()) {
        if (!x.is_str()) continue;
        ok = ok || matches_type(x.as_str(), v);
        want += (want.empty() ? "" : " 또는 ") + std::string(korean_type(x.as_str()));
      }
    }
    if (!ok) {
      if (v.is_num() && !std::isfinite(v.as_num())) add("유한한 숫자가 아님");
      else add(want + "이어야 함 (지금 " + korean_type(type_of(v)) + ")");
      return;  // 형식이 다르면 나머지 검사는 뜻이 없다
    }
  }
  if (const Json& e = s["enum"]; e.is_arr()) {
    bool found = false;
    std::string list;
    for (auto& x : e.arr()) {
      found = found || x == v;
      list += (list.empty() ? "" : ", ") + x.stringify();
    }
    if (!found) add("허용 값이 아님 (" + list + " 중 하나)");
  }
  if (s.has("const") && !(s["const"] == v)) add(s["const"].stringify() + "이어야 함");
  if (v.is_num()) {
    const double x = v.as_num();
    if (s["minimum"].is_num() && x < s["minimum"].as_num()) add(num_text(s["minimum"].as_num()) + " 이상이어야 함");
    if (s["maximum"].is_num() && x > s["maximum"].as_num()) add(num_text(s["maximum"].as_num()) + " 이하여야 함");
    if (s["exclusiveMinimum"].is_num() && x <= s["exclusiveMinimum"].as_num())
      add(num_text(s["exclusiveMinimum"].as_num()) + "보다 커야 함");
    if (s["exclusiveMaximum"].is_num() && x >= s["exclusiveMaximum"].as_num())
      add(num_text(s["exclusiveMaximum"].as_num()) + "보다 작아야 함");
  }
  if (v.is_str()) {
    const size_t n = utf8_length(v.as_str());
    if (s["minLength"].is_num() && double(n) < s["minLength"].as_num())
      add(num_text(s["minLength"].as_num()) + "글자 이상이어야 함");
    if (s["maxLength"].is_num() && double(n) > s["maxLength"].as_num())
      add(num_text(s["maxLength"].as_num()) + "글자 이하여야 함");
  }
  if (v.is_arr()) {
    const auto& a = v.arr();
    if (s["minItems"].is_num() && double(a.size()) < s["minItems"].as_num())
      add("항목이 " + num_text(s["minItems"].as_num()) + "개 이상이어야 함 (지금 " + std::to_string(a.size()) + "개)");
    if (s["maxItems"].is_num() && double(a.size()) > s["maxItems"].as_num())
      add("항목이 " + num_text(s["maxItems"].as_num()) + "개 이하여야 함 (지금 " + std::to_string(a.size()) + "개)");
    size_t first = 0;
    if (const Json& p = s["prefixItems"]; p.is_arr()) {
      for (; first < a.size() && first < p.arr().size(); ++first)
        check(p.arr()[first], a[first], path + "[" + std::to_string(first) + "]", out);
    }
    if (const Json& it = s["items"]; it.is_obj())
      for (size_t i = first; i < a.size(); ++i) check(it, a[i], path + "[" + std::to_string(i) + "]", out);
  }
  if (v.is_obj()) {
    const Json& props = s["properties"];
    if (const Json& req = s["required"]; req.is_arr())
      for (auto& r : req.arr())
        if (r.is_str() && !v.has(r.as_str())) out.push_back({join_path(path, r.as_str()), "꼭 있어야 함"});
    for (auto& [k, x] : v.obj()) {
      const Json& ps = props.is_obj() ? props[k] : Json::object();
      if (props.is_obj() && props.has(k)) {
        check(ps, x, join_path(path, k), out);
      } else if (const Json& ap = s["additionalProperties"]; ap.is_bool() && !ap.as_bool()) {
        out.push_back({join_path(path, k), "알 수 없는 칸"});
      } else if (ap.is_obj()) {
        check(ap, x, join_path(path, k), out);
      }
    }
  }
  for (const char* key : {"anyOf", "oneOf"}) {
    const Json& alts = s[key];
    if (!alts.is_arr() || alts.arr().empty()) continue;
    bool any = false;
    std::vector<SchemaIssue> first;
    for (auto& alt : alts.arr()) {
      std::vector<SchemaIssue> trial;
      check(alt, v, path, trial);
      if (trial.empty()) {
        any = true;
        break;
      }
      if (first.empty()) first = std::move(trial);
    }
    if (!any) out.insert(out.end(), first.begin(), first.end());
  }
  (void)before;
}

}  // namespace

std::vector<SchemaIssue> check_schema(const Json& schema, const Json& value) {
  std::vector<SchemaIssue> out;
  check(schema, value, "", out);
  return out;
}

std::string issues_text(const std::vector<SchemaIssue>& issues) {
  std::string s;
  for (auto& i : issues) {
    if (!s.empty()) s += "; ";
    s += i.path.empty() ? i.reason : i.path + ": " + i.reason;
  }
  return s;
}

Json schema_defaults(const Json& schema) {
  Json out = Json::object();
  const Json& props = schema["properties"];
  if (!props.is_obj()) return out;
  for (auto& [k, p] : props.obj())
    if (p.is_obj() && p.has("default")) out.set(k, p["default"]);
  return out;
}

Json strip_extensions(const Json& schema) {
  if (schema.is_arr()) {
    Json a = Json::array();
    for (auto& x : schema.arr()) a.push(strip_extensions(x));
    return a;
  }
  if (!schema.is_obj()) return schema;
  Json o = Json::object();
  for (auto& [k, x] : schema.obj())
    if (k.rfind("x-", 0) != 0) o.set(k, strip_extensions(x));
  return o;
}

}  // namespace prism::editor
