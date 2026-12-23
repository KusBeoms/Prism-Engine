// 사람(에디터)과 AI(MCP)가 같은 일을 할 수 있는지 본다. CI가 돌려 빈 곳이 다시 생기면 실패한다.
//
//   node tools/check-ui-coverage.mjs [--list]
//
// 원본: docs/api/prism-api.json(엔진 명령, tools/gen-api.mjs가 만든다), ImGui 소스(engine/src/ui), Electron 소스(editor-app/src).
// 상태를 바꾸는 명령(읽기 전용도, 사람 전용도 아닌 것)마다 두 에디터 모두에 사람이 부를 자리가 있어야 한다:
//   - ImGui: engine/src/ui 소스에 명령 이름이 나온다(메뉴, 패널, 3D 뷰 도구), 스키마에 x-context(오른쪽 클릭 메뉴),
//            기본 단축키(editor_commands.cpp의 default_keys), 또는 x-panel(플러그인 패널)
//   - Electron: 기능이 선언한 명령 이름 앞부분(src/features/*, engine/plugins/*/editor의 prefixes), editor-app 소스에 명령 이름, 또는 x-context
//            (3D 뷰와 아웃라이너의 오른쪽 클릭 메뉴), x-panel(다루는 기능이 없으면 저절로 만든 창)
// 일부러 사람 화면을 두지 않는 명령은 스키마에 "x-ui": "none"과 그 까닭("x-ui-why")을 단다.
// 또 이름이 읽는 명령 같은데(.info .list .get .status .state …) x-readonly가 없으면 실패한다:
// 읽기 전용 MCP에서 막히고, 사람 확인 모드에서 승인을 기다리게 된다. 일부러 그런 것은 아래 WRITES_ON_READ에 까닭과 함께 둔다.
// 읽는 명령에는 결과 모양(x-result)이 있어야 하고, x-result의 칸에는 모두 제목이 있어야 한다: 없으면 기능 창에 영어 키가 그대로 보인다
// (engine/src/editor/result_schemas.cpp. 실제 결과와 맞는지는 editor_result_schema_test.cpp가 본다).
import {existsSync, readFileSync, readdirSync} from 'node:fs';
import {join} from 'node:path';

const root = new URL('..', import.meta.url).pathname;
const read = (p) => readFileSync(join(root, p), 'utf8');
const walk = (dir, ext) => readdirSync(join(root, dir), {withFileTypes: true}).flatMap((e) =>
  e.isDirectory() ? walk(join(dir, e.name), ext) : ext.some((x) => e.name.endsWith(x)) ? [join(dir, e.name)] : []);

/** 읽는 이름인데 일부러 상태를 바꾸는 명령과 그 까닭 */
const WRITES_ON_READ = {
  'scene.find': 'select가 참이면 찾은 것을 고른다',
  'texlib.catalog': '처음 부르면 목록 받기를 시작한다(네트워크)',
  'context.commands': '오른쪽 클릭 메뉴를 열 때만 부른다',
  'terrain.path': '이름만 path인 지형 길 깎기 명령',
};
const READ_NAME = /\.(info|list|get|status|state|tree|node|history|cells|origin|frames|stats|memory|gpu|plugins|usages|overrides|slots|elements|formats|result|docs|command|area|lanes|path|edits|height|snap|validate|pick|check|catalog|find)$/;

const api = JSON.parse(read('docs/api/prism-api.json')).commands;
const imguiSrc = walk('engine/src/ui', ['.cpp', '.hpp']).map(read).join('\n');
const electronSrc = [...walk('editor-app/src', ['.ts']),
  ...readdirSync(join(root, 'engine/plugins')).filter((n) => !/^[._]/.test(n) && existsSync(join(root, 'engine/plugins', n, 'editor')))
    .flatMap((n) => walk(join('engine/plugins', n, 'editor'), ['.ts']))].map(read).join('\n');
const coreSrc = read('engine/src/editor/editor_commands.cpp');
const defaultKeys = new Set([...coreSrc.slice(coreSrc.indexOf('default_keys = {'), coreSrc.indexOf('};', coreSrc.indexOf('default_keys = {')))
  .matchAll(/\{"([a-z0-9.]+)",/g)].map((m) => m[1]));
const prefixes = [...electronSrc.matchAll(/prefixes:\s*\[([^\]]*)\]/g)].flatMap((m) => [...m[1].matchAll(/'([^']+)'/g)].map((x) => x[1]));
const named = (src, name) => src.includes(`"${name}"`) || src.includes(`'${name}'`);

const problems = [];
/** 결과 스키마에서 제목 없는 칸의 경로 */
function untitled(s, path = '') {
  if (!s || typeof s !== 'object') return [];
  const own = Object.entries(s.properties ?? {}).flatMap(([k, p]) => [...(p?.title ? [] : [`${path}${k}`]), ...untitled(p, `${path}${k}.`)]);
  return [...own, ...untitled(s.items, path)];
}
const rows = [];
for (const c of api) {
  const s = c.schema ?? {};
  const why = s['x-ui-why'];
  if (c.readonly && !s['x-result']) problems.push(`${c.name}: 읽는 명령인데 결과 모양(x-result)이 없음`);
  const bare = untitled(s['x-result']);
  if (bare.length) problems.push(`${c.name}: 결과 칸에 제목(title)이 없음: ${bare.join(', ')}`);
  if (s['x-ui'] === 'none') {
    if (!why) problems.push(`${c.name}: x-ui none에는 까닭(x-ui-why)이 있어야 함`);
    rows.push([c.name, '일부러 없음', why ?? '']);
    continue;
  }
  if (READ_NAME.test(c.name) && !c.readonly && !WRITES_ON_READ[c.name])
    problems.push(`${c.name}: 읽는 명령 같은데 x-readonly가 없음 (읽기 전용 MCP에서 막힌다). 상태를 바꾸면 이 파일의 WRITES_ON_READ에 까닭을 적는다`);
  if (c.readonly || c.human_only) continue;
  const ctx = Array.isArray(s['x-context']) && s['x-context'].length > 0;
  const imgui = named(imguiSrc, c.name) || ctx || defaultKeys.has(c.name) || !!s['x-panel'];
  const electron = prefixes.some((p) => c.name.startsWith(p)) || named(electronSrc, c.name) || ctx;
  if (!imgui) problems.push(`${c.name}: ImGui 에디터에 부를 자리가 없음 (메뉴·패널·3D 뷰 도구·x-context·단축키 중 하나, 아니면 "x-ui": "none"과 x-ui-why)`);
  if (!electron) problems.push(`${c.name}: Electron 에디터에 부를 자리가 없음 (기능의 commandPanel prefixes·패널·x-context 중 하나, 아니면 "x-ui": "none"과 x-ui-why)`);
  rows.push([c.name, `${imgui ? 'ImGui' : '-'} ${electron ? 'Electron' : '-'}`, '']);
}

if (process.argv.includes('--list')) for (const r of rows) console.log(r.join('\t'));
if (problems.length) {
  console.error(`사람·AI 빈 곳 ${problems.length}개:\n` + problems.map((p) => `  - ${p}`).join('\n'));
  process.exit(1);
}
console.log(`사람·AI 빈 곳 없음 (명령 ${api.length}개, 바꾸는 명령 ${rows.length}개)`);
