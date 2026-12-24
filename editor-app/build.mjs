// 묶기: 페이지(src/app → dist/app), main·preload(src/main → dist/main, CommonJS)
//   node build.mjs              Electron 판과 브라우저 판이 같이 쓰는 dist/app, Electron main
//   (dist/player: 내보낸 게임의 브라우저 판 페이지, dist/main/export-game.cjs: 명령줄 내보내기)
//   node build.mjs --web [엔진]  브라우저 판 올릴 폴더 dist/web(페이지 + engine/에 WASM 엔진)
import * as esbuild from 'esbuild';
import {cpSync, existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync} from 'node:fs';
import * as path from 'node:path';
import {editorApi, featuresPlugin} from './features.mjs';

mkdirSync('dist/app', {recursive: true});
cpSync('src/app/index.html', 'dist/app/index.html');
cpSync('icons/logo.svg', 'dist/app/logo.svg');
cpSync('src/app/ui-preview.html', 'dist/app/ui-preview.html');
const common = {bundle: true, metafile: true, sourcemap: true, logLevel: 'warning', target: 'es2022'};
const page = await esbuild.build({...common, entryPoints: {app: 'src/app/main.ts'}, outdir: 'dist/app', platform: 'browser', format: 'iife',
  loader: {'.svg': 'dataurl'}, alias: {'@prism/editor': editorApi}, nodePaths: [path.resolve('node_modules')], plugins: [featuresPlugin]});
// 코드 편집기(monaco)와 언어 워커: dist/app/code/. 코드 칸을 처음 열 때만 읽는다. CSP(script-src 'self') 안에서 도는 보통 스크립트로 묶는다
const LANGS = ['css', 'html', 'javascript', 'json', 'markdown', 'typescript', 'xml'];
const monacoParts = {
  name: 'monaco-parts',
  setup(b) {
    b.onResolve({filter: /^virtual:text\//}, (a) => ({path: path.resolve('..', a.path.slice('virtual:text/'.length)), namespace: 'text'}));
    b.onLoad({filter: /.*/, namespace: 'text'}, (a) => ({contents: readFileSync(a.path, 'utf8'), loader: 'text', watchFiles: [a.path]}));
    // 쓰지 않는 언어 80여 개와 외부 언어 서버(LSP) 연결은 뺀다
    b.onLoad({filter: /monaco-editor[\\/]esm[\\/]vs[\\/]languages[\\/]definitions[\\/][^\\/]+[\\/]register\.js$/}, (a) =>
      LANGS.includes(path.basename(path.dirname(a.path))) ? null : {contents: ''});
    b.onLoad({filter: /monaco-lsp-client[\\/]out[\\/]index\.js$/}, () => ({contents: 'export {};'}));
  },
};
const code = await esbuild.build({...common, sourcemap: false, minify: true, outdir: 'dist/app/code', platform: 'browser', format: 'iife',
  loader: {'.ttf': 'file'}, plugins: [monacoParts], entryPoints: {
    monaco: 'src/code/monaco.ts', 'editor.worker': 'monaco-editor/editor/editor.worker.js',
    ...Object.fromEntries([['ts', 'typescript'], ['css', 'css'], ['html', 'html'], ['json', 'json']]
      .map(([w, l]) => [`${w}.worker`, `monaco-editor/language/${l}/${w}.worker.js`]))}});
const main = await esbuild.build({...common, entryPoints: {main: 'src/main/main.ts', preload: 'src/main/preload.ts', 'serve-web': 'src/main/serve-web.ts', 'export-game': 'src/export/cli.ts'},
  outdir: 'dist/main', platform: 'node', format: 'cjs', outExtension: {'.js': '.cjs'}, external: ['electron']});
// 내보낸 게임의 브라우저 판 (src/export가 WASM 엔진·프로젝트와 함께 새 폴더에 담는다)
await esbuild.build({...common, sourcemap: false, minify: true, entryPoints: {player: 'src/player/main.ts'}, outdir: 'dist/player', platform: 'browser', format: 'iife'});
cpSync('src/player/static', 'dist/player', {recursive: true});
cpSync('src/app/ui-preview.html', 'dist/player/ui-preview.html');
cpSync('../LICENSE', 'dist/player/licenses/Prism Engine.txt');
for (const f of readdirSync('../engine/third_party_notices')) cpSync(`../engine/third_party_notices/${f}`, `dist/player/licenses/${f.replace(/\.(txt|md)$/, '')}.txt`);
// 묶음에 들어간 파일 목록. 앱 포장(package.mjs)이 남의 라이선스를 모을 때 읽는다
writeFileSync('dist/inputs.json', JSON.stringify([page, code, main].flatMap((r) => Object.keys(r.metafile.inputs))));
console.log('editor-app: dist/ 묶음 완료');

const web = process.argv.indexOf('--web');
if (web >= 0) {
  const engineDir = path.resolve(process.argv[web + 1] ?? process.env.PRISM_ENGINE_DIR ?? '../build/web/engine/apps/viewer');
  if (!existsSync(path.join(engineDir, 'prism_viewer.js'))) {
    console.error(`엔진이 없습니다: ${engineDir}/prism_viewer.js (먼저 웹 빌드: emcmake cmake --preset web 등)`);
    process.exit(1);
  }
  rmSync('dist/web', {recursive: true, force: true});
  cpSync('dist/app', 'dist/web', {recursive: true});
  mkdirSync('dist/web/engine', {recursive: true});
  for (const f of readdirSync(engineDir))
    if (/^prism_viewer\.(js|wasm|data)$/.test(f)) cpSync(path.join(engineDir, f), path.join('dist/web/engine', f));
  console.log('editor-app: dist/web/ 브라우저 판 완료 (정적 서버로 올린다. 시험: npm run serve:web)');
}
