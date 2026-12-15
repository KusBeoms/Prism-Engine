#pragma once
// 실제 지도 가져오기: OpenStreetMap(.osm XML), GeoJSON, Shapefile(.shp + .dbf) → 도시 원본의 도로·건물·구역.
// 경위도는 가져온 곳 한가운데를 원점으로 미터 평면에 편다 (동쪽 +x, 북쪽 -z). 투영 좌표(미터)는 한가운데만 옮긴다.
// 도로는 highway(또는 fclass) 값으로 등급을, oneway로 일방통행을 정한다. 건물은 바닥 다각형을 감싸는
// 가장 작은 돌린 사각형으로 놓고 층수는 building:levels나 height로 정한다. 땅 쓰임(landuse 등)은 구역이 된다.
// 원본 한도(도로 600, 건물 6000, 구역 400, 도로 점 400)를 넘는 것은 큰 것부터 남기고 경고에 적는다.
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "prism/city/json.hpp"

namespace prism::city {

struct GeoImportOptions {
  std::optional<double> lat0, lon0;  // 원점 (없으면 가져온 곳 한가운데)
  std::string prefix = "imp";        // 만드는 id 앞머리
  bool roads = true, buildings = true, zones = true;
  double max_extent = 7000;          // 이보다 넓으면 한가운데만 남긴다 (지형 격자 한도)
};

struct GeoImport {
  std::vector<Json> roads, buildings, zones;  // 도시 원본 꼴
  bool geographic = false;                    // 경위도였는가
  double lat0 = 0, lon0 = 0;                  // 쓴 원점 (경위도일 때)
  double min_x = 0, min_z = 0, max_x = 0, max_z = 0;  // 가져온 것의 범위 (미터)
  int skipped = 0;                            // 쓰지 않은 것 (보도·관계·한도 넘음 등)
  std::vector<std::string> warnings;
};

/** 읽는 중 쓰는 지물 하나 (선 또는 다각형, 좌표는 원래 단위) */
struct GeoFeature {
  bool polygon = false;
  std::vector<std::array<double, 2>> pts;  // (x 또는 경도, y 또는 위도)
  std::map<std::string, std::string> tags;
};

bool read_osm_xml(std::string_view xml, std::vector<GeoFeature>* out, std::string* error);
bool read_geojson(const Json& gj, std::vector<GeoFeature>* out, std::string* error);
bool read_shapefile(std::span<const std::uint8_t> shp, std::span<const std::uint8_t> dbf, std::vector<GeoFeature>* out,
                    std::string* error);

/** 지물 → 도시 원본 조각 */
GeoImport features_to_city(const std::vector<GeoFeature>& features, const GeoImportOptions& opts = {});

/** 경로 확장자로 형식을 골라 읽는다 (.osm .geojson .json .shp). .shp 옆의 .dbf가 있으면 속성을 읽는다 */
bool import_geo_file(const std::string& path, const GeoImportOptions& opts, GeoImport* out, std::string* error);

/** 도로 단면 이름 → 등급·차선 덮어쓰기·일방통행. 모르면 거짓.
 *  "2lane" 2차선(local), "4lane" 4차선(arterial2), "oneway" 일방통행(local), "alley" 골목(좁은 1차선, 보도 없음),
 *  등급 이름(expressway arterial1 arterial2 collector local)도 받는다 */
bool road_profile_preset(std::string_view name, Json* road);
/** 원본 도로의 지금 단면 이름 ("2lane" 등, 아니면 등급) */
std::string road_profile_name(const Json& road);

/** 평평한 지형 격자 (가장자리를 덮는 5m 칸, delta-cm-b64) */
Json flat_terrain(double min_x, double min_z, double max_x, double max_z, double height = 0);

}  // namespace prism::city
