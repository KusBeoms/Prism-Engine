# 플러그인 ABI만 담은 헤더 타깃. 플러그인은 이것만 링크한다.
add_library(prism_abi INTERFACE)
target_include_directories(prism_abi INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

# 커널: 로그, 명령 층, 메시지 버스, 플러그인 로더
add_library(prism_kernel STATIC
  src/kernel/log.cpp
  src/kernel/commands.cpp
  src/kernel/bus.cpp
  src/kernel/plugins.cpp
  src/kernel/kernel.cpp)
target_link_libraries(prism_kernel PUBLIC prism_abi PRIVATE prism_warnings)
if(NOT EMSCRIPTEN AND NOT WIN32)
  target_compile_definitions(prism_kernel PRIVATE PRISM_HAS_DLOPEN=1)
  target_link_libraries(prism_kernel PRIVATE ${CMAKE_DL_LIBS})
endif()

# kit: 로우폴리 프리미티브·팔레트·병합·샘플·시험장. GPU에 기대지 않는 순수 지오메트리.
add_library(prism_kit STATIC
  src/kit/rng.cpp
  src/kit/palette.cpp
  src/kit/geo.cpp
  src/kit/samples.cpp)
target_include_directories(prism_kit PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(prism_kit PRIVATE prism_warnings)

# gfx: 그리기 계산의 CPU 판(BRDF·DFG LUT, 하늘·SH·사전 필터 환경, 톤매핑, 그리기 설정). GPU에 기대지 않는다.
add_library(prism_gfx STATIC
  src/gfx/brdf.cpp
  src/gfx/sky.cpp
  src/gfx/atmosphere.cpp
  src/gfx/lights.cpp
  src/gfx/shadows.cpp
  src/gfx/local_shadows.cpp
  src/gfx/tonemap.cpp
  src/gfx/render_settings.cpp
  src/gfx/culling.cpp
  src/gfx/probes.cpp
  src/gfx/blend_order.cpp
  src/gfx/raytrace.cpp
  src/gfx/environment.cpp
  src/gfx/stars.cpp
  src/gfx/particles.cpp
  src/gfx/snow_tracks.cpp
  src/gfx/water.cpp
  src/gfx/ocean_fft.cpp
  src/gfx/ripples.cpp
  src/gfx/fire.cpp)
target_include_directories(prism_gfx PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(prism_gfx PRIVATE prism_warnings)

# city: 도시 생성기(city/ TS 이식). TS 판과 같은 비트를 내야 하므로 FMA 합치기를 끈다.
file(GLOB PRISM_CITY_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/city/*.cpp)
add_library(prism_city STATIC ${PRISM_CITY_SOURCES})
target_include_directories(prism_city PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(prism_city PRIVATE prism_warnings)
if(MSVC)
  target_compile_options(prism_city PRIVATE /fp:precise)
else()
  target_compile_options(prism_city PRIVATE -ffp-contract=off)
endif()

# 예시 도시 원본(JSON)을 에디터에 담는다 (씬에 도시가 없을 때 보이고 고치는 도시)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated_editor/city_sample_json.hpp
  COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/apps/scene/city_sample.json
          -DOUT=${CMAKE_CURRENT_BINARY_DIR}/generated_editor/city_sample_json.hpp
          -DNAME=kCitySampleJson -P ${CMAKE_CURRENT_SOURCE_DIR}/apps/scene/embed_json.cmake
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/apps/scene/city_sample.json ${CMAKE_CURRENT_SOURCE_DIR}/apps/scene/embed_json.cmake
  COMMENT "예시 도시 JSON을 에디터 헤더로")

# image: 그림 파일 읽기(PNG·JPG·TGA·HDR·EXR·KTX2·WebP)와 zlib. 바깥 라이브러리 없이 직접 짰다.
add_library(prism_image STATIC
  src/image/image.cpp
  src/image/zlib.cpp
  src/image/zip.cpp
  src/image/png.cpp
  src/image/jpeg.cpp
  src/image/tga_hdr.cpp
  src/image/exr_ktx2.cpp
  src/image/webp.cpp src/image/encode.cpp)
target_include_directories(prism_image PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(prism_image PRIVATE prism_warnings)

# editor: 에디터 코어(씬 노드, 실행 취소 기록, 명령 검사, MCP 규칙). 화면 없이도 돈다.
add_library(prism_editor STATIC
  src/editor/schema.cpp
  src/editor/scene.cpp
  src/editor/geometry.cpp
  src/editor/decal.cpp
  src/editor/lights.cpp
  src/editor/mirrors.cpp
  src/editor/post_volumes.cpp
  src/editor/weather_zones.cpp
  src/editor/particles.cpp
  src/editor/water.cpp
  src/editor/fx.cpp
  src/editor/probe_volumes.cpp src/editor/physics.cpp src/editor/physics_query.cpp
  src/editor/colliders.cpp src/editor/joints.cpp src/editor/vehicle.cpp src/editor/editor_game_vehicle.cpp src/editor/soft.cpp src/editor/editor_game_soft.cpp src/editor/ragdoll.cpp src/editor/editor_game_ragdoll.cpp src/editor/editor_physics.cpp src/editor/editor_anim.cpp src/editor/editor_audio.cpp
  src/editor/editor_light_commands.cpp
  src/editor/mesh.cpp
  src/editor/prefab.cpp
  src/editor/material.cpp
  src/editor/mesh_io.cpp
  src/editor/anim.cpp
  src/editor/audio.cpp src/editor/audio_contact.cpp src/editor/audio_space.cpp src/editor/audio_nature.cpp src/editor/acoustics.cpp src/editor/sockets.cpp src/editor/editor_socket_commands.cpp src/editor/nav.cpp src/editor/nav_avoid.cpp src/editor/editor_nav.cpp src/editor/editor_game_nav.cpp
  src/editor/anim_io.cpp
  src/editor/mesh_io_3ds.cpp
  src/editor/mesh_io_dae.cpp
  src/editor/mesh_io_fbx.cpp
  src/editor/mesh_io_usd.cpp
  src/editor/editor_asset_commands.cpp
  src/editor/editor_mesh_commands.cpp
  src/editor/editor_layout_commands.cpp
  src/editor/editor_library_commands.cpp
  src/editor/result_schemas.cpp
  src/editor/editor_perf_commands.cpp
  src/editor/editor_city_commands.cpp
  src/editor/editor_terrain_commands.cpp
  src/editor/editor_paint_commands.cpp
  src/editor/editor_world_commands.cpp
  src/editor/game_input.cpp
  src/editor/game_save.cpp
  src/editor/editor_game.cpp src/editor/editor_game_anim.cpp src/editor/editor_game_ik.cpp src/editor/editor_anim_graph.cpp src/editor/editor_morph.cpp src/editor/game_anim.cpp src/editor/anim_graph.cpp
  src/editor/editor_play.cpp
  src/editor/world.cpp
  src/editor/simplify.cpp
  src/editor/editor_render_commands.cpp
  src/editor/editor_environment_commands.cpp
  src/editor/editor_particle_commands.cpp
  src/editor/editor_water_commands.cpp
  src/editor/editor_fx_commands.cpp
  src/editor/editor_material_commands.cpp
  src/editor/editor_texlib_commands.cpp
  src/editor/texlib.cpp
  src/editor/image_preview.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/generated_editor/city_sample_json.hpp
  src/editor/shader_live.cpp
  src/editor/editor.cpp
  src/editor/editor_commands.cpp
  src/editor/editor_transform_commands.cpp
  src/editor/editor_file_commands.cpp
  src/editor/project_file.cpp
  src/editor/editor_outliner_commands.cpp
  src/editor/state.cpp
  src/editor/mcp_server.cpp)
set_source_files_properties(src/editor/project_file.cpp PROPERTIES COMPILE_DEFINITIONS "PRISM_ENGINE_VERSION=\"${PROJECT_VERSION}\"")
target_include_directories(prism_editor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated_editor)
target_link_libraries(prism_editor PUBLIC prism_kernel prism_city prism_gfx prism_image PRIVATE prism_warnings)
if(NOT EMSCRIPTEN AND NOT WIN32)
  target_compile_definitions(prism_editor PRIVATE PRISM_HAS_DLOPEN=1)
endif()
# 온라인 재질 라이브러리(texlib.cpp)의 내려받기: 네이티브는 일꾼 스레드, 웹은 브라우저 fetch
if(EMSCRIPTEN)
  target_link_options(prism_editor PUBLIC -sFETCH=1)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(prism_editor PRIVATE Threads::Threads)
endif()
# 셰이더 고쳐 보기(shader_live.cpp)가 쓰는 naga: 빌드가 찾은 것 (없으면 PATH의 naga)
if(NOT EMSCRIPTEN AND PRISM_NAGA AND NOT PRISM_SHIP)
  file(TO_CMAKE_PATH "${PRISM_NAGA}" PRISM_NAGA_CMAKE_PATH)
  target_compile_definitions(prism_editor PRIVATE "PRISM_NAGA_PATH=\"${PRISM_NAGA_CMAKE_PATH}\"")
endif()

# GPU 층 (RHI). 헤더만 담은 API 타깃과 백엔드 구현.
add_library(prism_gpu_api INTERFACE)
target_include_directories(prism_gpu_api INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(EMSCRIPTEN)
  # emdawnwebgpu: Dawn이 관리하는 webgpu.h 구현(브라우저 WebGPU 위). Emscripten 4.0.10 이상.
  add_library(prism_gpu STATIC src/gpu/webgpu/wgpu_device.cpp)
  target_link_libraries(prism_gpu PUBLIC prism_gpu_api PRIVATE prism_warnings)
  target_compile_options(prism_gpu PUBLIC --use-port=emdawnwebgpu)
  target_link_options(prism_gpu PUBLIC --use-port=emdawnwebgpu)
else()
  add_library(prism_gpu STATIC src/gpu/native_device.cpp)
  target_link_libraries(prism_gpu PUBLIC prism_gpu_api PRIVATE prism_warnings)
  if(PRISM_VULKAN)
    find_package(Vulkan REQUIRED)
    target_sources(prism_gpu PRIVATE src/gpu/vulkan/vk_device.cpp)
    target_link_libraries(prism_gpu PRIVATE Vulkan::Vulkan)
    # Vulkan 구조체는 {sType}만 주고 나머지를 0으로 채우는 관용구를 쓴다.
    set_source_files_properties(src/gpu/vulkan/vk_device.cpp PROPERTIES COMPILE_OPTIONS
      $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wno-missing-field-initializers>)
  endif()
  target_compile_definitions(prism_gpu PUBLIC PRISM_VULKAN=$<BOOL:${PRISM_VULKAN}>)
  if(APPLE)
    enable_language(OBJCXX)
    target_sources(prism_gpu PRIVATE src/gpu/metal/mtl_device.mm)
    set_source_files_properties(src/gpu/metal/mtl_device.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    target_link_libraries(prism_gpu PRIVATE "-framework Metal" "-framework QuartzCore" "-framework Foundation")
  endif()
endif()

# 엔진 공용 셰이더
prism_add_shaders(prism_shaders SHADERS
  triangle=shaders/triangle.wgsl
  mesh=shaders/mesh.wgsl
  pbr=shaders/pbr.wgsl
  material=shaders/material.wgsl
  raytrace=shaders/raytrace.wgsl
  shadow=shaders/shadow.wgsl
  sky=shaders/sky.wgsl
  fog=shaders/fog.wgsl
  post=shaders/post.wgsl
  compute_check=shaders/compute_check.wgsl
  particles=shaders/particles.wgsl
  smoke_shadow=shaders/smoke_shadow.wgsl
  outline=shaders/outline.wgsl
  snow_tracks=shaders/snow_tracks.wgsl
  clouds=shaders/clouds.wgsl
  clouds_noise=shaders/clouds_noise.wgsl
  precip=shaders/precip.wgsl
  lightning=shaders/lightning.wgsl
  water=shaders/water.wgsl
  ocean_fft=shaders/ocean_fft.wgsl
  ripples=shaders/ripples.wgsl
  night_sky=shaders/night_sky.wgsl
  stars=shaders/stars.wgsl
  fx=shaders/fx.wgsl
  compute_draw=shaders/compute_draw.wgsl
  skin=shaders/skin.wgsl
  instance_check=shaders/instance_check.wgsl
  RAY_QUERY pbr material raytrace
  RASTER pbr material)

# 에디터 UI: Dear ImGui를 RHI로 그린다 (네이티브·웹 같은 코드). cmake/PrismImGui.cmake가 ImGui를 가져온다.
include(PrismImGui)
prism_add_shaders(prism_ui_shaders SHADERS
  imgui=shaders/imgui.wgsl)
add_library(prism_ui STATIC
  src/ui/imgui_renderer.cpp
  src/ui/editor_ui.cpp
  src/ui/editor_ui_layout.cpp
  src/ui/editor_ui_outliner.cpp
  src/ui/editor_ui_assets.cpp
  src/ui/editor_ui_material.cpp
  src/ui/editor_ui_texlib.cpp
  src/ui/editor_ui_light.cpp
  src/ui/editor_ui_physics.cpp
  src/ui/editor_ui_anim.cpp src/ui/editor_ui_audio.cpp
  src/ui/editor_ui_perf.cpp
  src/ui/editor_ui_world.cpp
  src/ui/editor_ui_render.cpp
  src/ui/editor_ui_environment.cpp
  src/ui/editor_ui_city.cpp
  src/ui/viewport.cpp
  src/ui/viewport_elements.cpp
  src/ui/viewport_lights.cpp
  src/ui/viewport_volumes.cpp
  src/ui/viewport_physics.cpp src/ui/viewport_joints.cpp
  src/ui/viewport_anim.cpp src/ui/viewport_audio.cpp src/ui/viewport_curve.cpp src/ui/viewport_nav.cpp src/ui/editor_ui_nav.cpp
  src/ui/viewport_fly.cpp
  src/ui/viewport_play.cpp
  src/ui/viewport_city.cpp)
target_include_directories(prism_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(prism_ui PUBLIC prism_gpu prism_imgui prism_editor PRIVATE prism_ui_shaders prism_warnings)

# 플러그인 틀 (plugin.scaffold가 복사한다). 테스트와 prism_mcp에 붙여 늘 빌드되는지 본다.
add_subdirectory(plugins/_template)
add_subdirectory(plugins/ui)
add_subdirectory(plugins/game)
add_subdirectory(plugins/net)
add_subdirectory(plugins/script)
# 엔진 앱(뷰어·MCP·API 덤프·게임 플레이어)에 기본으로 붙는 플러그인
set(PRISM_ENGINE_PLUGINS prism_plugin_ui prism_plugin_game prism_plugin_net prism_plugin_script)  # 대상 이름 prism_ui는 ImGui 화면 라이브러리라 plugin_을 붙인다

add_subdirectory(apps/common)
add_subdirectory(apps/triangle)
add_subdirectory(apps/compute)
add_subdirectory(apps/scene)
add_subdirectory(apps/ui_check)
add_subdirectory(apps/viewer)
add_subdirectory(apps/app)
add_subdirectory(apps/mcp)
add_subdirectory(apps/host)
