# 플러그인 빌드. 엔진의 CMakeLists에서 add_subdirectory로 넣고,
# 실행 파일에 prism_link_plugins(<exe> ... prism_template)로 붙인다.
# SHARED를 주면 공유 라이브러리도 만들어 에디터에서 다시 불러오기(plugin.reload)를 할 수 있다(맥·리눅스).
prism_add_plugin(prism_template ID prism_template SHARED SOURCES template.cpp)
