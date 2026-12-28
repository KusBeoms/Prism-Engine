# 웹(노드)에서 도는 시험은 기본 16MB 힙에 갇히지 않도록 늘어나게 한다(도시 생성 시험이 더 쓴다).
if(EMSCRIPTEN)
  add_link_options(-sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB)
endif()

prism_add_plugin(prism_test_hello ID prism_test_hello SHARED SOURCES plugins/hello/hello.cpp)
prism_add_plugin(prism_test_dep ID prism_test_dep SOURCES plugins/dep/dep.cpp)

add_executable(prism_kernel_tests
  main.cpp
  kernel_test.cpp
  plugins_test.cpp
  math_test.cpp)
target_link_libraries(prism_kernel_tests PRIVATE prism_kernel prism_test_hello prism_test_dep prism_warnings)
target_include_directories(prism_kernel_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
prism_link_plugins(prism_kernel_tests prism_test_hello prism_test_dep)
# 공유 라이브러리 플러그인 읽기는 dlopen이 있는 곳(리눅스·맥)에서만 시험한다.
if(TARGET prism_test_hello_shared AND NOT WIN32)
  add_dependencies(prism_kernel_tests prism_test_hello_shared)
  target_compile_definitions(prism_kernel_tests PRIVATE
    PRISM_TEST_HELLO_LIB="$<TARGET_FILE:prism_test_hello_shared>")
endif()

if(EMSCRIPTEN)
  add_test(NAME prism_kernel_tests COMMAND node $<TARGET_FILE:prism_kernel_tests>)
else()
  add_test(NAME prism_kernel_tests COMMAND prism_kernel_tests)
endif()

# kit 비교 테스트: fixtures/kit.txt는 gen_kit.ts(TS kit)가 만든 기준이다.
set(PRISM_KIT_FIXTURE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/kit.txt)
add_executable(prism_kit_tests main.cpp kit_test.cpp)
target_link_libraries(prism_kit_tests PRIVATE prism_kit prism_warnings)
target_include_directories(prism_kit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(EMSCRIPTEN)
  target_compile_definitions(prism_kit_tests PRIVATE PRISM_KIT_FIXTURE="/fixtures/kit.txt")
  target_link_options(prism_kit_tests PRIVATE "--embed-file=${PRISM_KIT_FIXTURE_SRC}@/fixtures/kit.txt")
  set_property(TARGET prism_kit_tests APPEND PROPERTY LINK_DEPENDS ${PRISM_KIT_FIXTURE_SRC})
  add_test(NAME prism_kit_tests COMMAND node $<TARGET_FILE:prism_kit_tests>)
else()
  target_compile_definitions(prism_kit_tests PRIVATE PRISM_KIT_FIXTURE="${PRISM_KIT_FIXTURE_SRC}")
  add_test(NAME prism_kit_tests COMMAND prism_kit_tests)
endif()

# citygen 비교 테스트: fixtures/city.txt는 gen_city.ts(TS citygen)가 만든 기준이다.
set(PRISM_CITY_FIXTURE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/city.txt)
add_executable(prism_city_tests main.cpp city_test.cpp city_partial_test.cpp)
target_link_libraries(prism_city_tests PRIVATE prism_city prism_warnings)
target_include_directories(prism_city_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(EMSCRIPTEN)
  target_compile_definitions(prism_city_tests PRIVATE PRISM_CITY_FIXTURE="/fixtures/city.txt")
  target_link_options(prism_city_tests PRIVATE "--embed-file=${PRISM_CITY_FIXTURE_SRC}@/fixtures/city.txt")
  set_property(TARGET prism_city_tests APPEND PROPERTY LINK_DEPENDS ${PRISM_CITY_FIXTURE_SRC})
  add_test(NAME prism_city_tests COMMAND node $<TARGET_FILE:prism_city_tests>)
else()
  target_compile_definitions(prism_city_tests PRIVATE PRISM_CITY_FIXTURE="${PRISM_CITY_FIXTURE_SRC}")
  add_test(NAME prism_city_tests COMMAND prism_city_tests)
endif()

# 에디터 코어: 실행 취소 기록, 명령 검사, MCP 규칙, 플러그인 관리 (틀 플러그인을 붙여 늘 빌드되는지 본다)
add_executable(prism_editor_tests main.cpp editor_test.cpp editor_transform_test.cpp editor_file_test.cpp editor_project_test.cpp editor_mesh_test.cpp editor_mesh_formats_test.cpp editor_mesh_edit_test.cpp editor_layout_test.cpp editor_prefab_test.cpp editor_material_test.cpp editor_decal_test.cpp editor_light_test.cpp editor_perf_test.cpp editor_city_test.cpp editor_terrain_test.cpp editor_world_test.cpp editor_play_test.cpp editor_post_test.cpp editor_probe_test.cpp physics_test.cpp editor_physics_test.cpp physics_joint_test.cpp editor_anim_test.cpp editor_audio_test.cpp acoustics_test.cpp audio_contact_test.cpp audio_space_test.cpp audio_ambience_test.cpp audio_nature_test.cpp editor_nav_test.cpp editor_texlib_test.cpp editor_environment_test.cpp editor_particles_test.cpp editor_socket_test.cpp editor_clouds_test.cpp editor_reflections_test.cpp editor_fog_test.cpp editor_rain_test.cpp editor_snow_test.cpp editor_water_test.cpp editor_night_test.cpp editor_fx_test.cpp editor_result_schema_test.cpp editor_incremental_test.cpp)
target_link_libraries(prism_editor_tests PRIVATE prism_editor prism_template prism_warnings)
target_include_directories(prism_editor_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
prism_link_plugins(prism_editor_tests prism_template)
if(EMSCRIPTEN)
  add_test(NAME prism_editor_tests COMMAND node $<TARGET_FILE:prism_editor_tests>)
else()
  target_compile_definitions(prism_editor_tests PRIVATE PRISM_TEMPLATE_DIR="${PROJECT_SOURCE_DIR}/engine/plugins/_template")
  add_test(NAME prism_editor_tests COMMAND prism_editor_tests)
endif()

# 소리 CPU 시간을 재는 도구. 검사가 아니라 ctest에 넣지 않는다 (tools/bench/run.sh)
add_executable(prism_audio_bench audio_bench.cpp)
target_link_libraries(prism_audio_bench PRIVATE prism_editor prism_warnings)
prism_link_plugins(prism_audio_bench)

# 에디터 화면: GPU 없이 ImGui 프레임을 돌려 패널·단축키·팔레트·폼이 에디터 명령으로 이어지는지 본다
add_executable(prism_editor_ui_tests main.cpp editor_ui_test.cpp editor_ui_panels_test.cpp editor_ui_mesh_test.cpp editor_ui_assets_test.cpp editor_ui_perf_test.cpp ui_font_test.cpp viewport_test.cpp)
target_link_libraries(prism_editor_ui_tests PRIVATE prism_ui prism_template prism_warnings)
prism_link_plugins(prism_editor_ui_tests prism_template)
target_include_directories(prism_editor_ui_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(EMSCRIPTEN)
  add_test(NAME prism_editor_ui_tests COMMAND node $<TARGET_FILE:prism_editor_ui_tests>)
else()
  add_test(NAME prism_editor_ui_tests COMMAND prism_editor_ui_tests)
endif()

# 그리기 수식(BRDF·IBL·톤매핑·품질)의 CPU 판
add_executable(prism_gfx_tests main.cpp gfx_test.cpp)
target_link_libraries(prism_gfx_tests PRIVATE prism_gfx prism_shaders prism_warnings)
target_include_directories(prism_gfx_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(EMSCRIPTEN)
  add_test(NAME prism_gfx_tests COMMAND node $<TARGET_FILE:prism_gfx_tests>)
else()
  add_test(NAME prism_gfx_tests COMMAND prism_gfx_tests)
endif()

# 그림 읽기: fixtures/images는 gen_images.py(Pillow)가 만든 파일과 Pillow가 푼 기준(*.ref.png)이다.
set(PRISM_IMAGE_FIXTURE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/images)
add_executable(prism_image_tests main.cpp image_test.cpp zip_test.cpp)
target_link_libraries(prism_image_tests PRIVATE prism_image prism_gpu_api prism_warnings)
target_include_directories(prism_image_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(EMSCRIPTEN)
  target_compile_definitions(prism_image_tests PRIVATE PRISM_IMAGE_FIXTURES="/fixtures/images")
  target_link_options(prism_image_tests PRIVATE "--embed-file=${PRISM_IMAGE_FIXTURE_DIR}@/fixtures/images")
  add_test(NAME prism_image_tests COMMAND node $<TARGET_FILE:prism_image_tests>)
else()
  target_compile_definitions(prism_image_tests PRIVATE PRISM_IMAGE_FIXTURES="${PRISM_IMAGE_FIXTURE_DIR}")
  add_test(NAME prism_image_tests COMMAND prism_image_tests)
endif()
