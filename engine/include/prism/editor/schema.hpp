// 명령 인자와 컴포넌트 값을 JSON Schema(쓰는 부분만)로 검사한다.
// 에디터 입력 칸, 인스펙터의 빨간 표시, MCP 인자 오류가 모두 같은 검사를 쓴다.
//
// 지원: type(문자열이나 배열; "integer" 포함), enum, const, minimum, maximum, exclusiveMinimum,
// exclusiveMaximum, minLength, maxLength, minItems, maxItems, items, prefixItems, properties,
// required, additionalProperties(false나 스키마), anyOf, oneOf(하나만 맞는지 대신 하나라도 맞는지).
// "x-"로 시작하는 키와 title, description, default는 검사에 쓰지 않는다.
#pragma once

#include <string>
#include <vector>

#include "prism/city/json.hpp"

namespace prism::editor {

using Json = city::Json;

struct SchemaIssue {
  std::string path;    // "position[2]" 같은 위치. 맨 위면 빈 문자열
  std::string reason;  // 사람이 읽는 이유 (한국어)
};

std::vector<SchemaIssue> check_schema(const Json& schema, const Json& value);
// 이슈들을 "path: reason; ..." 한 줄로
std::string issues_text(const std::vector<SchemaIssue>& issues);
// 스키마의 default 값들로 객체를 만든다(properties의 default만).
Json schema_defaults(const Json& schema);
// MCP 도구 inputSchema용: "x-"로 시작하는 키를 모두 뺀 사본
Json strip_extensions(const Json& schema);

}  // namespace prism::editor
