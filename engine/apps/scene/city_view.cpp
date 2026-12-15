#include "city_view.hpp"

#include <exception>

#include "city_sample_json.hpp"
#include "prism/city/city_build.hpp"
#include "prism/city/json.hpp"
#include "prism/city/schema.hpp"
#include "prism/city/validate.hpp"

namespace prism::scene {

const char* city_sample_json() { return kCitySampleJson; }

CityMesh build_city_mesh(std::string* error) {
  CityMesh m;
  try {
    const city::Json src = city::Json::parse(kCitySampleJson);
    // 웹 빌드는 예외를 끄므로 빌드가 던지기 전에 먼저 검증해서 오류를 문자열로 돌려준다.
    const city::ValidationResult v = city::validate_city_source(src);
    if (!v.ok) {
      if (error) *error = "원본 검증 실패: " + (v.errors.empty() ? std::string() : v.errors.front().path + " " + v.errors.front().code);
      return {};
    }
    const city::CitySource cs = city::read_source(src, false);
    m = city::preview_mesh(city::build_city(cs));
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return {};
  }
  if (m.triangles.empty() && error) *error = "도시 메시가 비었음";
  return m;
}

}  // namespace prism::scene
