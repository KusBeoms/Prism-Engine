#pragma once
// city.source.json 순수 검증 (city/city-validate.ts, city-validate-port.ts 이식).
// 첫 오류에서 멈추지 않고 최대 200개까지 모은다. 경로·코드·문구가 TS 판과 같다.
#include <stdexcept>
#include <string>
#include <vector>

#include "prism/city/json.hpp"

namespace prism::city {
struct ValidationError {
  std::string path, code, msg;
};
struct ValidationResult {
  bool ok = true;
  std::vector<ValidationError> errors;
};
ValidationResult validate_city_source(const Json& raw);
/** 빌드 전 검증 실패: 메시지는 앞 3개 오류 (TS BuildError 와 같은 글자) */
struct BuildError : std::runtime_error {
  std::vector<ValidationError> errors;
  explicit BuildError(std::vector<ValidationError> e);
};
}  // namespace prism::city
