// 명령의 결과 모양과 칸 이름(x-result). 에디터 기능 창은 키 대신 여기 제목을 보이고, TS 타입과 API 문서도 여기서 나온다.
//
// 결과 모양은 짧은 글로 적는다:  키:형=제목  (쉼표로 잇는다. 제목을 빼면 아래 이름 사전에서 찾는다)
//   s 글 · n 수 · i 정수 · b 참거짓 · S 글 목록 · N 수 목록 · * 아무 값(정해지지 않은 모양) · {칸들} 객체 · [칸들] 객체 목록
//   @render 그리기 설정 칸 전부 · @settings 에디터 설정 칸 전부
// 명령 스키마에 이미 x-result가 있으면 그대로 두고 빠진 제목만 사전으로 채운다.
// 에디터 밖에서 등록하는 명령(kernel.*, viewer.*, 플러그인)은 자기 스키마에 직접 단다.
// tools/check-ui-coverage.mjs가 제목 없는 칸을, editor_result_schema_test.cpp가 실제 결과에 있는데 여기 없는 칸을 잡는다.
#include <map>
#include <string>
#include <string_view>

#include "editor_impl.hpp"

namespace prism::editor {
namespace {

using Names = std::map<std::string, const char*, std::less<>>;

// "명령:키"가 있으면 그것, 없으면 "키"
const Names& names() {
  static const Names n = {
      // 어디에나
      {"id", "번호"}, {"ids", "번호 목록"}, {"name", "이름"}, {"title", "제목"}, {"description", "설명"}, {"kind", "종류"},
      {"type", "종류"}, {"count", "개수"}, {"total", "모두"}, {"items", "항목"}, {"nodes", "노드"}, {"node", "노드"}, {"scene", "씬"},
      {"scenes", "씬 목록"}, {"path", "경로"}, {"enabled", "켜기"}, {"active", "켜짐"}, {"position", "위치"}, {"rotation", "회전(도)"},
      {"scale", "크기 배율"}, {"size", "크기"}, {"radius", "반지름(m)"}, {"width", "가로"}, {"height", "높이(m)"}, {"at", "자리"},
      {"color", "색"}, {"material", "재질"}, {"materials", "재질"}, {"mode", "방식"}, {"quality", "품질"}, {"settings", "설정"},
      {"state", "상태"}, {"status", "상태"}, {"error", "오류"}, {"errors", "오류"}, {"warnings", "경고"}, {"version", "버전"},
      {"schema", "입력 칸 정의"}, {"plugin", "플러그인"}, {"plugins", "플러그인"}, {"command", "명령"}, {"commands", "명령"},
      {"tool", "MCP 도구"}, {"keys", "단축키"}, {"readonly", "읽기만"}, {"time", "시각(초)"}, {"ms", "걸린 시간(ms)"},
      {"seconds_ago", "몇 초 전"}, {"triangles", "삼각형"}, {"vertices", "정점"}, {"bytes", "메모리(바이트)"}, {"mb", "메모리(MB)"},
      {"points", "점"}, {"origin", "원점"}, {"cell", "셀"}, {"cells", "셀"}, {"key", "키"}, {"value", "값"}, {"values", "값"},
      {"preset", "미리 설정"}, {"presets", "미리 설정"}, {"drawn", "지금 그린 것"}, {"source", "출처"}, {"file", "파일"},
      {"layer", "레이어"}, {"layers", "레이어"}, {"folder", "폴더"}, {"folders", "폴더"}, {"tags", "태그"}, {"speed", "빠르기(m/s)"},
      {"direction", "방향"}, {"distance", "거리(m)"}, {"level", "수준"}, {"message", "내용"}, {"text", "글"}, {"from", "시작"}, {"to", "끝"},
      {"revision", "고친 횟수"}, {"asset", "에셋"}, {"parent", "부모"}, {"children", "자식"}, {"components", "컴포넌트"}, {"pending", "기다리는 것"},
      {"playing", "재생 중"}, {"running", "돌고 있음"}, {"visible", "보임"}, {"locked", "잠금"}, {"hidden", "숨김"}, {"mass", "무게(kg)"},
      {"gain", "크기 배율"}, {"length", "길이"}, {"reason", "까닭"}, {"issues", "문제"}, {"ok", "맞음"}, {"over", "예산 넘음"},
      {"shape", "모양"}, {"velocity", "속도(m/s)"}, {"weight", "먹는 정도"},
      // 시간·날씨·바람
      {"clock", "실제 시계 따르기"}, {"time_scale", "시간 빠르기"}, {"auto_street_lights", "가로등 저절로"}, {"date", "날짜"}, {"hour", "시각"},
      {"latitude", "위도"}, {"longitude", "경도"}, {"utc_offset", "시간대(UTC와 차이)"}, {"north_azimuth", "북쪽 방위각(도)"},
      {"now", "지금"}, {"sun", "해"}, {"moon", "달"}, {"elevation", "고도(도)"}, {"azimuth", "방위각(도)"}, {"phase", "위상"},
      {"illumination", "밝은 비율"}, {"night", "밤"}, {"time.get:running", "시간 흐름"}, {"time.set:running", "시간 흐름"},
      {"cloud_cover", "구름 양"}, {"cloud_type", "구름 종류"}, {"precipitation", "강수 세기"}, {"precip_kind", "내리는 것 (auto는 기온으로)"},
      {"wetness", "젖음"}, {"puddles", "웅덩이"}, {"snow_cover", "눈 덮임"}, {"snow_depth", "눈 깊이(m)"}, {"temperature", "기온(℃)"}, {"humidity", "습도"}, {"fog", "안개"},
      {"wind_direction", "바람 방향(도)"}, {"wind_speed", "바람 빠르기(m/s)"}, {"gust", "돌풍"}, {"lightning_rate", "1분 번개 수"},
      {"dust", "먼지"}, {"current", "지금 값"}, {"at_view", "카메라 자리의 값"}, {"changing", "바뀌는 중"}, {"progress", "진행"},
      {"seconds_left", "남은 시간(초)"}, {"accumulation", "쌓이고 마르는 빠르기"}, {"zones", "날씨 구역"}, {"weight_at_view", "카메라 자리에서 먹는 정도"},
      {"seed", "씨앗"}, {"weather.get:state", "목표 날씨"}, {"weather.set:state", "목표 날씨"}, {"weather.preset:state", "목표 날씨"},
      {"weather.presets:state", "날씨 값"}, {"wet_per_hour", "젖는 빠르기(시간당)"}, {"dry_per_hour", "마르는 빠르기(시간당)"},
      {"puddle_per_hour", "웅덩이 차는 빠르기(시간당)"}, {"puddle_dry_per_hour", "웅덩이 마르는 빠르기(시간당)"},
      {"snow_per_hour", "눈 쌓이는 빠르기(시간당)"}, {"melt_per_hour", "눈 녹는 빠르기(시간당)"},
      // 입자·물·불
      {"particles_estimate", "입자 수(어림)"}, {"gpu_bytes", "GPU 메모리(바이트)"}, {"emitters", "방출기"}, {"emitting", "내뿜는 중"},
      {"rate", "1초에 내뿜는 수"}, {"lifetime", "수명(초)"}, {"max_particles", "최대 입자"}, {"estimate", "입자 수(어림)"}, {"blend", "섞는 방식"},
      {"capacity", "자리 수"}, {"spawned", "새로 생긴 수"}, {"ocean", "바다"}, {"wind", "바람"}, {"bodies", "물 판"}, {"wave_height", "유의 파고(m)"}, {"curved", "곡선 강"},
      {"flow_speed", "흐르는 빠르기(m/s)"}, {"underwater", "카메라가 물 밑"}, {"found", "찾음"}, {"water.info:level", "수면 높이(m)"},
      {"water.height:level", "잔잔한 수면 높이(m)"}, {"water.height:height", "물결 높이(m)"}, {"explosions", "폭발"}, {"decals", "자국"}, {"by_kind", "종류마다"},
      {"fires", "불 영역"}, {"ignited", "불붙은 칸"}, {"extinguished", "꺼진 칸"}, {"burning", "타는 칸"}, {"burnt", "탄 칸"}, {"grid", "칸 수"}, {"heat_haze", "열 아지랑이"}, {"age", "지난 시간(초)"}, {"serial", "차례"},
      {"fx.info:cells", "칸 수"}, {"scorch", "그을음"}, {"soot", "검댕"}, {"wet", "젖은 자국"}, {"crack", "금"}, {"leaves", "낙엽"}, {"paint", "페인트"},
      // 소리
      {"bands_hz", "주파수 띠(Hz)"}, {"room", "방 크기"}, {"enclosure", "막힌 정도"}, {"rt60", "잔향 시간(낮은·가운데·높은 소리, 초)"}, {"boxes", "소리를 막는 상자"},
      {"reflections", "초기 반사"}, {"voices", "들리는 소리"}, {"audio.env.info:wet", "잔향 크기"}, {"rain", "비"}, {"snow", "눈"}, {"thunder", "1분 천둥 수"},
      {"sky", "하늘이 트인 정도"}, {"roof", "지붕에 막히는 정도(낮은·가운데·높은 소리)"}, {"hardness", "땅 단단함"},
      {"audio.ambience.info:wet", "땅 젖음"}, {"point", "점"}, {"audio.material.presets:name", "프리셋"}, {"audio.material.of:id", "노드"}, {"audio.material.of:from", "값의 출처"},
      // 소켓·2D 화면
      {"sockets", "소켓"}, {"socket", "소켓"}, {"attached", "붙은 노드"}, {"requests", "요청"}, {"mimeType", "그림 형식"}, {"loaded", "읽음"},
  };
  return n;
}

const std::map<std::string, const char*, std::less<>>& shapes() {
  static const char* const kGrade =
      "volumes:i=후처리 구역 수,active:[id:i,name:s,weight:n]=먹는 구역,"
      "grade:{bloom:n=블룸,exposure_ev:n=노출 보정(EV),saturation:n=채도,contrast:n=대비,temperature:n=색온도,tint:N=색 곱하기,vignette:n=비네트}=섞은 색 보정";
  static const char* const kProbe =
      "volumes:i=프로브 볼륨 수,active:{id:i,name:s,origin:N=격자 첫 점,counts:N=격자 수,spacing:N=간격(m)}=쓰는 볼륨,"
      "total:i=구울 프로브,baked:i=구운 프로브,ready:b=쓸 수 있음,bakes:i=다 구운 횟수,bake_ms:n=굽는 시간(ms),rays:b=광선으로 굽기,request:i=굽기 요청 횟수,probes:i=프로브 수";
  static const std::string post = std::string(kGrade) + ",point:N=본 자리";
  static const std::string render_info =
      std::string("width:i=그린 가로(픽셀),height:i=그린 세로(픽셀),pbr:b=PBR로 그림,taa:b=TAA(시간 안티에일리어싱),bloom_levels:i=블룸 단계,"
                  "env_bakes:i=환경광 구운 횟수,env_bake_ms:n=환경광 굽기(ms),lights:i=그린 광원,lights_total:i=모든 광원,shadow_cascades:i=그림자 단계,"
                  "shadow_draws:i=그림자 그리기 수,batched_nodes:i=묶어 그리는 노드 수,batch_draws:i=묶음 그리기 수,local_shadows:i=그림자를 드리운 점·스포트·면광 수,local_shadow_draws:i=광원 그림자 그리기 수,shadow_from:s=그림자를 만든 빛,"
                  "sky:{phase:s=하늘 때,direct:s=직사광,direction:N=빛이 오는 쪽,mode:s=하늘 방식,atmosphere_ms:n=대기 계산(ms),atmosphere_builds:i=대기 계산 횟수,"
                  "clouds:b=구름,clouds_volumetric:b=볼륨 구름,cloud_shadow:b=구름 그림자,fog:b=안개,fog_volumetric:b=볼륨 안개,precip_drops:i=빗방울·눈송이,rain_cover:b=비 가림,rain_splashes:i=튀는 물방울,lightning:n=번개 밝기,bolt_segments:i=번개 줄기 토막 수,"
                  "night_sky:b=밤하늘,star_limit:n=보이는 별 등급,stars_drawn:i=그린 별 수,planets_drawn:i=그린 행성 수,rainbow:n=무지개,aerial:b=공기 원근,direct_color:N=직사광 색,image_error:s=하늘 그림 오류}=하늘,post:{") +
      kGrade + "}=후처리,probes:{" + kProbe +
      "}=프로브 간접광,reflections:{ssr:b=화면 반사,mirrors:i=거울 수,planar_mirror:i=평면 반사 거울,planar_width:i=평면 반사 가로(픽셀),planar_height:i=평면 반사 세로(픽셀)}=반사,"
      "rt:{active:b=켜짐,hardware:b=하드웨어 광선으로 추적,hardware_supported:b=장치가 하드웨어 광선을 받음,path_trace:b=경로 추적,triangles:i,instances:i=놓인 메시,meshes:i=메시 종류,bytes:i,build_ms:n=준비 시간(ms),path_samples:i=쌓인 표본,"
      "pixel_gi:b=픽셀 간접광,gi_width:i=간접광 가로(픽셀),gi_height:i=간접광 세로(픽셀),method:s=광선 계산 방식}=레이트레이싱,quality:s=품질,"
      "settings:@render=그리기 설정,effective:@render=품질까지 합친 실제 값";
  static const char* const kTexture =
      "id:s=재질 id,name:s,base_color:N=바탕색,roughness:n=거칠기,metallic:n=금속도,emissive:N=스스로 내는 빛,emissive_strength:n=내는 빛 세기,base_map:s=바탕색 그림,"
      "normal_map:s=법선 그림,normal_strength:n=법선 세기,roughness_map:s=거칠기 그림,metallic_map:s=금속도 그림,ao_map:s=가림 그림,ao_strength:n=가림 그림 세기,uv_scale:N=그림 반복,acoustic:*=소리 값,alpha_mode:s=비침(opaque·cutout·blend),opacity:n=불투명도,alpha_cutoff:n=알파 오려내기,transmission:n=빛 투과,ior:n=굴절률,thin:b=얇은 유리,version:i=형식 버전,path:s=파일,"
      "base_map_file:s=바탕색 그림 파일,normal_map_file:s=법선 그림 파일,roughness_map_file:s=거칠기 그림 파일,metallic_map_file:s=금속도 그림 파일,ao_map_file:s=가림 그림 파일,nodes:i=쓰는 노드 수";
  static const char* const kPlugin =
      "name:s,version:s,source:s=붙은 방식,active:b=켜짐,enabled:b=켜기 설정,engine_api:i=엔진 API 버전,depends:S=의존 플러그인,commands:S=등록한 명령";
  static const std::string plugin_list = std::string("plugins:[") + kPlugin + "]=플러그인,hot_reload:b=실행 중 다시 불러오기";
  static const char* const kSpace =
      "cell:N=원점 셀,key:s=원점 셀 번호,camera:N=카메라 자리(m),moves:i=원점 옮긴 횟수,farthest_m:n=가장 먼 내용(m),precision_mm:n=위치 정밀도(mm),"
      "precision_warn:b=정밀도 경고,active:b=원점 옮기기 켜짐";
  static const std::string world_cells = std::string("origin:{") + kSpace +
      "}=원점,streaming:b=스트리밍,radius:n=올리는 반경(m),focus:[cell:N,key:s=셀 번호]=따라가는 자리,total:i=모든 셀,loaded:i=올린 셀,loaded_triangles:i=올린 삼각형,"
      "loaded_bytes:i=올린 메모리(바이트),cells:[key:s=셀 번호,cell:N,state:s,lod:i=LOD 단계,distance:n,city_triangles:i=도시 삼각형,node_triangles:i=노드 삼각형,triangles:i,"
      "nodes:i,bytes:i,over_budget:b=예산 넘음,user_unloaded:b=사람이 내림,focus:b=따라가는 셀,job:s=하는 일]=셀";
  static const char* const kTree = "id:i,name:s,components:S,hidden:b,locked:b,visible:b,layer:s";
  static const std::string tree = std::string("scene:s,nodes:[") + kTree + ",children:[" + kTree + ",children:*]],city:b=도시가 있음";
  static const char* const kLaneEdge = "key:s=차로 키,a:N=시작점,b:N=끝점,one_way:b=한쪽 길,on:b=켜짐,added:b=손으로 더함";
  static const std::string lanes = std::string("count:i=차로 수,automatic:i=저절로 만든 것,off:i=끈 것,added:i=손으로 더한 것,edges:[") + kLaneEdge + "]=차로";
  static const std::map<std::string, const char*, std::less<>> m = {
      {"anim.info",
       "id:i=애니메이터 노드,clips:[index:i=차례,name:s,length:n=길이(초),channels:i=채널 수,keys:i=키 수,key_times:N=키 시각(초),events:[time:n=시각(초),name:s]=사건,root:b=루트 모션]=클립,"
       "tracks:[mode:s=섞는 방식,items:[clip:i=클립,name:s,start:n=시작(초),end:n=끝(초)]=놓인 클립]=트랙,time:n=지금 시각(초),view:s=보기,active:i=고른 클립,length:n=길이(초),"
       "range:N=재생 구간(초),loop:b=되풀이,auto_key:b=저절로 키 찍기,ik:b=IK,autoplay:s=게임이 시작될 때 재생할 클립,joints:i=관절 수,key_target:{clip:i=클립,time:n}=키가 들어갈 곳,"
       "pose:[path:s=관절,position:N,rotation:N,scale:N,used:b=기본자세와 다름]=지금 포즈,path:s=관절,keys:[prop:s=속성,t:n=시각(초),v:N=값,interp:s=보간]=키"},
      {"anim.graph.set", "id:i=애니메이터 노드"},
      {"anim.graph.info",
       "id:i=애니메이터 노드,clips:S=고를 수 있는 클립,joints:S=클립이 움직이는 관절,graph:*=상태 기계 원본 (없으면 null),error:s=쓸 수 없는 까닭,"
       "now:S=층마다 지금 상태 (게임 중),live:*=값의 지금 값 (게임 중)"},
      {"morph.info", "id:i=메시 노드,morphs:[name:s,value:n=무게,vertices:i=움직이는 정점]=표정,animator:i=키가 들어갈 애니메이터 (없으면 0)"},
      {"morph.key", "clip:i=클립,time:n=시각(초),keys:i=찍은 표정"},
      {"asset.list",
       "root:s=에셋 폴더,items:[id:s=에셋 id,kind:s,name:s,folder:s,path:s=파일,color:N,roughness:n=거칠기,metallic:n=금속도,version:i=형식 버전,nodes:i=노드 수,"
       "triangles:i,vertices:i,materials:i=재질 슬롯 수,size:N,source:s=원본 파일,base_map:s=바탕색 그림]=에셋,folders:S"},
      {"asset.preview", "ready:[id:s=에셋 id,url:s=PNG 데이터 주소]=만든 그림,pending:S=만드는 중,none:S=그림이 없거나 못 읽음"},
      {"asset.usages", "nodes:[scene:s,id:i,name:s,kind:s]=쓰는 노드,prefabs:[id:s=프리팹 id,name:s]=담은 프리팹"},
      {"audio.clip.check", "seconds:n=길이(초),rate:i=표본율(Hz),channels:i=채널"},
      {"audio.contact.info",
       "enabled:b,gain:n=접촉 소리 크기,ground:s=땅 재질,impacts:i=부딪히는 소리,continuous:i=긁힘·굴림 소리,events:i=받은 사건,dropped:i=버린 사건,"
       "recent:[kind:s,a:s=첫째 재질,b:s=둘째 재질,strength:n=세기,speed:n]=마지막 사건"},
      {"audio.get", "scene:s,audio:*=소리 설정 원본"},
      {"audio.info",
       "device:b=소리 장치 열림,rate:i=표본율(Hz),master:n=전체 크기,listener:N=듣는 자리,sources:[id:i,name:s,clip:s=소리 파일,volume:n=크기,loop:b=되풀이,"
       "min_distance:n=다 들리는 거리(m),max_distance:n=안 들리는 거리(m),enabled:b,autoplay:b=플레이하면 재생,distance:n,playing:b,gain:n=지금 들리는 크기,"
       "pan:n=좌우(-1 왼쪽 1 오른쪽),time:n=재생 시각(초),length:n=길이(초)]=소리 노드"},
      {"city.building.pick",
       "found:b,building:{id:s=건물 id,x:n=X(m),z:n=Z(m),w:n=가로(m),d:n=세로(m),rot:n=회전,height:n,generated:b=자동으로 생김}=건물"},
      {"city.edits.list",
       "kept:i=지켜진 것,lost:i=못 지킨 것,items:[id:s=편집 id,kind:s,at:N,reason:s=까닭,held:b=지켜짐,target:s=고친 것]=손으로 고친 것"},
      {"city.get", "scene:s,city:*=도시 원본"},
      {"city.info",
       "own:b=이 씬의 도시,ok:b=생성됨,roads:i=도로,zones:i=구역,parcels:i=필지,edits:i=손으로 고친 것,buildings:i=건물,props:i=소품,junctions:i=교차로,rejected:i=거른 것,"
       "warnings:i,ms:n=생성 시간(ms),cells:i=도시 칸,changed_cells:i=마지막에 바뀐 칸,revision:i"},
      {"city.snap", "ok:b=찾음,x:n=X(m),y:n=높이(m),z:n=Z(m),road:s=도로,kind:s=붙은 곳,s:n=도로를 따라 잰 거리(m),offset:n=가운데 선에서 거리(m)"},
      {"city.validate", "errors:i,rejects:i=거른 것,warnings:i,items:[level:s,where:s=어디,code:s=분류,msg:s=내용,at:N]=목록"},
      {"component.list", "components:[name:s,title:s,description:s,plugin:s,schema:*]=컴포넌트"},
      {"context.commands", "on:s=누른 곳,commands:[name:s=명령,title:s,keys:S,needs_args:b=입력이 필요함]"},
      {"cursor.get", "position:N=3D 커서 자리"},
      {"edit.history",
       "position:i=적용된 기록 수,entries:[index:i=차례,label:s=한 일,command:s,origin:s=누가,seconds_ago:n,nodes:N=바뀐 노드,applied:b=적용됨]=기록"},
      {"environment.get", "scene:s,environment:*=환경 설정 원본"},
      {"file.formats", "import:S=가져오기,export:S=내보내기,later:S=나중에 더할 것"},
      {"file.status",
       "scenes:[name:s,path:s=파일,dirty:b=저장 안 한 것 있음,active:b=지금 연 씬],cells:[cell:s,cx:i=셀 X,cz:i=셀 Z,nodes:i=노드 수,status:s=저장 상태],"
       "autosave:{minutes:n=간격(분),dir:s=폴더,recovery:b=복구할 것 있음}=자동 저장,format_version:i=파일 형식 버전"},
      {"help.command",
       "name:s=명령,tool:s,title:s,description:s,keys:S,readonly:b,irreversible:s=되돌릴 수 없는 까닭,human_only:b=사람만,schema:*,markdown:s=도움말 글"},
      {"help.docs", "markdown:s=문서"},
      {"inspector.check", "ok:b,issues:[path:s=칸,reason:s]"},
      {"inspector.get",
       "ids:N=노드,count:i=고른 수,name:s,components:[name:s,title:s,fields:[key:s,title:s,schema:*,value:*,mixed:b=노드마다 다름,issues:*=맞지 않는 까닭]=칸],partial:S=일부 노드에만 있는 컴포넌트"},
      {"keymap.list", "bindings:[command:s,title:s,keys:S]=단축키"},
      {"layer.get", "scene:s,layers:[name:s,visible:b,locked:b,color:N]"},
      {"layer.list", "layers:[name:s,visible:b,locked:b,color:N,count:i=노드 수]"},
      {"light.list",
       "lights:[id:i,name:s,type:s,enabled:b,color:N,intensity:n=세기,unit:s=단위,candela:n=광도(cd),range:n=닿는 거리(m),cone_deg:n=바깥 각(도),inner_deg:n=안쪽 각(도),"
       "width:n=가로(m),height:n=세로(m),cast_shadow:b=그림자,position:N,direction:N=비추는 쪽]=광원,"
       "street:{lamps:i=가로등 수,on:b=켜짐,lumens:n=밝기(lm),kelvin:n=색온도(K)}=도시 가로등,max_per_frame:i=한 프레임 최대 광원"},
      {"log.list", "entries:[seq:i=차례,level:s,message:s,source:s=낸 곳,seconds_ago:n,node:i=원인 노드,count:i=되풀이]=알림"},
      {"material.get", kTexture},
      {"material.poll", "reloaded:S=다시 읽은 재질"},
      {"material.slots", "id:i=노드,slots:[slot:i=슬롯 번호,name:s,triangles:i,material:s=재질 id,material_name:s=재질 이름]=재질 슬롯"},
      {"material.state", "materials:*=재질 값 원본"},
      {"mcp.activity", "nodes:[id:i,name:s,seconds_ago:n]=AI가 바꾼 노드"},
      {"mcp.pending", "pending:[id:i=요청 번호,command:s,title:s,args:*=입력,seconds_ago:n]=기다리는 요청"},
      {"mcp.status",
       "enabled:b=켜짐,readonly:b=AI는 읽기만,approval:b=사람 확인 받기,transport:s=연결 방식,localhost_only:b=이 컴퓨터만,client:s=연결한 프로그램,calls:i=부른 횟수,pending:i=기다리는 요청"},
      {"measure.distance", "distance:n,horizontal:n=수평 거리(m),delta:N=축마다 차이(m),from:N=시작점,to:N=끝점"},
      {"mesh.edit.elements", "vertices:*=점,edges:*=선,faces:*=면,truncated:b=다 싣지 못함"},
      {"mesh.info", "vertices:i,triangles:i,materials:S=재질 슬롯 이름,slots:i=재질 슬롯 수,loose_parts:i=떨어진 덩어리,asset:s=메시 에셋,merged_parts:i=합친 조각"},
      {"nav.agents", "agents:[id:n=노드,state:s=상태,feet:*=자리,goal:*=목표,target?:n=따라가는 노드,speed:n=빠르기(m/s),path:*=남은 길]=에이전트"},
      {"nav.area", "area:s=칸 종류,y:n=땅 높이(m)"},
      {"nav.info",
       "node:i=설정 노드,settings:{use_city:b=도시 도로 쓰기,cell:n=칸 크기(m),agent_radius:n=사람 반지름(m),agent_height:n=사람 키(m),max_slope:n=오를 수 있는 기울기(도),"
       "max_step:n=오를 수 있는 턱(m),size:n=범위(m)},range:N=범위(m),stats:{tiles:i=타일,rebuilt:i=다시 만든 타일,kept:i=그대로 둔 타일,removed:i=없앤 타일,ms:n,"
       "walk_m2:n=걷는 넓이(m²),road_m2:n=차도 넓이(m²),steep_m2:n=가파른 넓이(m²),blocked_m2:n=막힌 넓이(m²)}=칸 통계,"
       "lanes:{edges:i=차로 수,automatic:i=저절로 만든 것,off:i=끈 것,added:i=손으로 더한 것}=차로,walk_edges:i=걷는 길 연결,"
       "sim:{running:b,people:i=사람,cars:i=차,stopped_cars:i=멈춘 차,time:n,mean_car_speed:n=평균 차 빠르기(m/s)}=군중"},
      {"nav.lanes", lanes.c_str()},
      {"nav.path", "points:*=꺾이는 점,length:n=길이(m)"},
      {"nav.sim.info",
       "running:b,time:n,people:i=사람,cars:i=차,stopped_cars:i=멈춘 차,mean_car_speed:n=평균 차 빠르기(m/s),agents:[kind:s,pos:N=자리,speed:n]=사람과 차"},
      {"node.state",
       "nodes:[id:i,hidden:b,locked:b,unpickable:b=클릭 안 됨,layer:s,own:{hidden:b,locked:b,unpickable:b=클릭 안 됨,layer:s}=자기 값]"},
      {"palette.search", "commands:[name:s=명령,title:s,description:s,keys:S,readonly:b,needs_args:b=입력이 필요함]"},
      {"perf.frames", "frames:N=프레임 시간(ms),budget_ms:n=예산(ms),avg_ms:n=평균(ms),max_ms:n=최대(ms),p95_ms:n=느린 5% 기준(ms),over:i=예산 넘은 프레임,fps:n=초당 프레임"},
      {"perf.gpu", "supported:b=잴 수 있음,passes:[name:s,ms:n]=패스,total_ms:n=모두(ms)"},
      {"perf.memory",
       "gpu:{textures:{bytes:i,mb:n,count:i}=재질 그림,meshes:{bytes:i,mb:n,count:i}=노드 메시,city:{bytes:i,mb:n}=도시,hlod:{bytes:i,mb:n}=합친 메시,geometry:{bytes:i,mb:n}=모양 전체,"
       "total_mb:n=모두(MB),device:{buffers:{bytes:i,mb:n,count:i}=버퍼,textures:{bytes:i,mb:n,count:i}=텍스처,mb:n=모두(MB)}=장치에 잡힌 모두}=GPU 메모리,budgets:{textures_mb:n=그림(MB),geometry_mb:n=모양(MB),cell_triangles:i=셀 삼각형,cell_mb:n=셀 메모리(MB)}=예산,"
       "over:{textures:b=그림,geometry:b=모양},mesh_assets:{bytes:i,mb:n,count:i}=메시 에셋(CPU),"
       "cells:[cell:N,state:s,triangles:i,mb:n,city_mb:n=도시(MB),nodes_mb:n=노드(MB),nodes:i=노드 수,over_budget:b=예산 넘음],cells_total:i=모든 셀,cells_over:i=예산 넘은 셀,cells_mb:n=셀 메모리(MB)"},
      {"perf.plugins",
       "plugins:[plugin:s,cpu_ms:n=CPU(ms),command_ms:n=명령(ms),calls:i=명령 부른 횟수,message_ms:n=메시지(ms),messages:i=받은 메시지,gpu_ms:n=GPU(ms)],gpu_supported:b=GPU 시간을 잴 수 있음"},
      {"perf.rate",
       "fps:n=초당 프레임,frame_ms:n=프레임 시간(ms),cpu_ms:n=CPU(ms),gpu_ms:n=GPU(ms),gpu_supported:b=GPU 시간을 잴 수 있음,uncapped:b=제한을 풀었음,can_uncap:b=제한을 풀 수 있음"},
      {"perf.slow", "threshold_ms:n=느리다고 보는 시간(ms),commands:[name:s=명령,ms:n=걸린 시간(ms),ago_s:n=몇 초 전]=느린 명령(새것부터)"},
      {"perf.stats",
       "frame_ms:n=프레임 시간(ms),fps:n=초당 프레임,draw_calls:i=그리기 호출,vertices:i,triangles:i,nodes:i=모든 노드,visible_nodes:i=보이는 노드,"
       "culling:{enabled:b=켜짐,tested:i=살펴본 것,frustum:i=화면 밖,occluded:i=가려짐,occluders:i=가리개}=컬링,streaming:{cells:i=모든 셀,loaded:i=올라온 셀,queued:i=기다리는 셀,uploaded:i=올린 도시 칸,upload_ms:n=올린 시간(ms)}=셀 스트리밍,view:N=3D 뷰 크기(픽셀),scene:s"},
      {"physics.get", "scene:s,physics:*=물리 설정 원본"},
      {"physics.info",
       "playing:b=플레이 중,static:i=멈춘 몸체,dynamic:i=움직이는 몸체,kinematic:i=스스로 가는 몸체,awake:i=깨어 있음,sleeping:i=잠듦,contacts:i=닿은 곳,show_colliders:b=충돌체 보이기,"
       "bodies:[id:i,name:s,kind:s,shape:s=실제 모양,asked_shape:s=고른 모양,fitted:b=메시에 맞춤,center:N=가운데,half:N=반 크기(m),radius:n,points:i=껍질 점 수,faces:i=껍질 면 수,"
       "triangles:i,bounds_lo:N=감싼 상자 아래,bounds_hi:N=감싼 상자 위,mass:n,friction:n=마찰,bounce:n=튀기,velocity:N,sleeping:b=잠듦]=몸체,"
       "joints:[id:i,name:s,type:s=종류,a:i=매인 몸체,b:i=상대 몸체(0이면 월드),ok:b=이어짐,value:n=지금 값(도나 m),force:n=붙드는 힘(N),broken:b=끊어짐]=관절"},
      {"play.changes",
       "count:i=바뀐 수,changes:[id:i,name:s,kind:s,fields:S=바뀐 것,by_play:b=시뮬레이션이 옮김,by_edit:b=플레이 중 고침]=바뀐 노드"},
      {"play.state",
       "active:b=플레이 중,paused:b=멈춤,scene:s,mode:s=플레이 방식,time:n,frames:i=프레임 수,bodies:i=몸체 수,"
       "player:{feet:N=발 자리,eye:N=눈 자리,velocity:N,on_ground:b=땅에 닿음}=플레이어,changes:i=바뀐 노드"},
      {"plugin.list", plugin_list.c_str()},
      {"post.at", post.c_str()},
      {"prefab.overrides",
       "instance:i=복사본 노드,prefab:s=프리팹 id,name:s,overrides:[id:i,path:s=프리팹 안 자리,component:s=컴포넌트,key:s=칸]=덮어쓴 칸,added:N=덧붙인 노드"},
      {"probe.info", kProbe},
      {"render.get", "scene:s,render:*=그리기 설정 원본"},
      {"render.info", render_info.c_str()},
      {"scene.list", "scenes:[name:s,nodes:i=노드 수,active:b=지금 연 씬],active:s=지금 연 씬"},
      {"scene.node", "id:i,name:s,parent:i,children:N,components:*"},
      {"scene.tree", tree.c_str()},
      {"selection.get", "ids:N=고른 번호,nodes:[id:i,name:s]=고른 노드,city:b=도시를 고름"},
      {"settings.get", "settings:@settings=설정,schema:*"},
      {"shader.list",
       "shaders:[name:s,status:s,file:b=고친 파일 씀,path:s=파일,error:s,line:i=오류 줄,column:i=오류 칸,revision:i]=셰이더,dir:s=고칠 폴더,compiler:s=컴파일러"},
      {"shader.source", "name:s,status:s,file:b=고친 파일 씀,path:s=파일,error:s,line:i=오류 줄,column:i=오류 칸,revision:i,source:s=원문"},
      {"status.get",
       "scene:s,selection:i=고른 수,nodes:i=노드 수,triangles:i,cell:N,precision_mm:n=위치 정밀도(mm),precision_warn:b=정밀도 경고,frame_ms:n=프레임 시간(ms),fps:n=초당 프레임,"
       "draws:i=그리기 호출,shader_errors:b=셰이더 오류 있음,dirty:b=저장 안 한 것 있음,saved:s=저장 상태,history:{undo:i=되돌리기,redo:i=다시 하기}=기록 수,"
       "mcp:{enabled:b=켜짐,readonly:b=AI는 읽기만,approval:b=사람 확인 받기,pending:i=기다리는 요청}=MCP,warnings:i,errors:i"},
      {"terrain.edits",
       "edits:[id:s=편집 id,kind:s,plant:s=심은 것,at:N,radius:n,width:n=폭(m),mode:s,strength:n=세기,density:n=밀도(m²당),layer:s=바닥 층,erase:b=지우개,points:i=점 수,road:s=도로]=지형 편집,"
       "grid:N=격자 칸 수,origin:N=격자 첫 점,cell:n=칸 크기(m),grass:i=풀 포기,trees:i=나무,capped:b=너무 많아 줄임"},
      {"terrain.height", "inside:b=지형 안,y:n=땅 높이(m)"},
      {"texlib.status",
       "base_url:s=주소,cache_dir:s=캐시 폴더,available:b=받을 수 있음,state:s=목록 상태,count:i=재질 수,skipped:i=건너뛴 줄,error:s,previews_in_dataset:b=미리보기 있음,"
       "pending:i=기다리는 파일,fetching:S=받는 중,recent:[id:s=라이브러리 id,material:s=만든 재질 id]=최근에 받은 것"},
      {"world.cells", world_cells.c_str()},
      {"world.origin", kSpace},
  };
  return m;
}

const char* title_of(std::string_view command, std::string_view key) {
  const Names& n = names();
  if (const auto it = n.find(std::string(command) + ":" + std::string(key)); it != n.end()) return it->second;
  if (const auto it = n.find(key); it != n.end()) return it->second;
  return nullptr;
}

// 짧은 글 → JSON 스키마
struct Parser {
  std::string_view command, s;
  const Json& render;
  size_t i = 0;

  bool at(char c) const { return i < s.size() && s[i] == c; }

  Json object(char end) {
    Json props = Json::object();
    while (i < s.size() && !(end && at(end))) {
      const size_t colon = s.find(':', i);
      const std::string key(s.substr(i, colon - i));
      i = colon + 1;
      Json v = type();
      if (at('=')) {
        const size_t from = ++i;
        while (i < s.size() && !at(',') && !at('}') && !at(']')) ++i;
        v.set("title", std::string(s.substr(from, i - from)));
      } else if (const char* t = title_of(command, key)) {
        v.set("title", t);
      }
      props.set(key, std::move(v));
      if (at(',')) ++i;
    }
    if (end) ++i;
    Json o = Json::object();
    o.set("type", "object");
    o.set("properties", std::move(props));
    return o;
  }

  static Json simple(const char* type) {
    Json j = Json::object();
    j.set("type", type);
    return j;
  }
  static Json list(Json item) {
    Json j = simple("array");
    j.set("items", std::move(item));
    return j;
  }

  Json type() {
    const char c = s[i++];
    switch (c) {
      case 's': return simple("string");
      case 'n': return simple("number");
      case 'i': return simple("integer");
      case 'b': return simple("boolean");
      case 'S': return list(simple("string"));
      case 'N': return list(simple("number"));
      case '{': return object('}');
      case '[': return list(object(']'));
      case '@': {
        const size_t from = i;
        while (i < s.size() && s[i] >= 'a' && s[i] <= 'z') ++i;
        Json o = simple("object");
        o.set("properties", s.substr(from, i - from) == "render" ? render : Editor::settings_schema()["properties"]);
        return o;
      }
      default: return Json::object();  // '*'
    }
  }
};

void fill_titles(std::string_view command, Json& schema) {
  if (!schema.is_obj()) return;
  for (auto& [k, v] : schema.obj()) {
    if (k == "properties" && v.is_obj()) {
      for (auto& [key, p] : v.obj()) {
        if (!p.is_obj()) continue;
        if (!p.has("title"))
          if (const char* t = title_of(command, key)) p.set("title", t);
        fill_titles(command, p);
      }
    } else if (k == "items") {
      fill_titles(command, v);
    }
  }
}

}  // namespace

std::string with_result_schema(const char* name, const char* schema) {
  if (!Json::valid(schema)) return schema;
  const auto it = shapes().find(std::string_view(name));
  Json s = Json::parse(schema);
  if (!s.is_obj()) return schema;
  if (s.has("x-result")) {
    Json r = s["x-result"];
    fill_titles(name, r);
    s.set("x-result", std::move(r));
  } else if (it != shapes().end()) {
    static const Json render = Json::parse(render_settings_properties());
    Parser p{name, it->second, render};
    s.set("x-result", p.object('\0'));
  } else {
    return schema;
  }
  return s.stringify();
}

}  // namespace prism::editor
