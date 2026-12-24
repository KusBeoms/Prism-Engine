// 내보낸 게임의 브라우저 판: game/game.json과 game/game.prism을 받아 WASM 엔진(--game)에서 첫 씬을 열고 플레이한다.
// 스크립트가 없는 프로젝트는 걸어 다니기(play.start walk)로 연다. 소리와 마우스 가두기는 사람이 눌러야 되므로 시작 단추를 둔다.
import {loadWasmEngine, openFileSet} from '../app/engine.js';
import {startGame} from './runtime.js';
import {bytesSource, openZip} from './zip.js';

interface GameInfo {format: number; name: string; scene: string}

const $ = <T extends HTMLElement>(id: string) => document.getElementById(id) as T;
const canvas = $<HTMLCanvasElement>('canvas'), cover = $('cover'), message = $('message'), start = $<HTMLButtonElement>('start');
/** 검사(e2e)가 읽는다 */
const state = {ready: false, playing: false, mode: '', errors: [] as string[], engine: null as unknown};
(globalThis as {prismGame?: unknown}).prismGame = state;

async function load(path: string): Promise<Uint8Array<ArrayBuffer>> {
  const r = await fetch(path);
  if (!r.ok) throw new Error(`${path}을(를) 받지 못함 (${r.status})`);
  const total = Number(r.headers.get('content-length')) || 0;
  if (!r.body || !total || r.headers.get('content-encoding')) return new Uint8Array(await r.arrayBuffer());
  const out = new Uint8Array(total);
  let at = 0;
  const reader = r.body.getReader();
  for (let c = await reader.read(); !c.done; c = await reader.read()) {
    if (at + c.value.length > total) throw new Error(`${path}의 크기가 맞지 않음`);
    out.set(c.value, at);
    at += c.value.length;
    message.textContent = `불러오는 중… ${Math.round(at / total * 100)}%`;
  }
  return out.subarray(0, at);
}

async function boot(): Promise<void> {
  if (location.protocol === 'file:') throw new Error('이 게임은 웹 서버에 올려야 열립니다.\n시험 삼아 보려면 이 폴더에서 "npx serve"나 "python3 -m http.server"를 실행하고 나온 주소를 여세요.');
  if (!('gpu' in navigator)) throw new Error('이 브라우저는 WebGPU를 쓸 수 없습니다. 최신 크롬이나 에지로, https 주소에서 열어 주세요.');
  const info = JSON.parse(new TextDecoder().decode(await load('game/game.json'))) as GameInfo;
  const bytes = await load('game/game.prism');
  const zip = await openZip(bytesSource(bytes));
  const manifest = JSON.parse(new TextDecoder().decode((await zip.read('project.json'))!)) as Record<string, unknown>;
  const scripts = [...zip.entries.keys()].some((n) => n.startsWith('scripts/'));
  message.textContent = '엔진을 켜는 중…';
  const engine = await loadWasmEngine('engine/', canvas, (line) => console.log(line), ['--host', '--game']);
  state.engine = engine;
  openFileSet(engine, {path: 'game.prism', name: 'game.prism', files: [{rel: 'game.prism', bytes}]});
  if (info.scene) engine.call('scene.open', {name: info.scene});
  engine.scriptsBlocked = false;  // 내보낸 사람이 넣은 자기 게임의 화면이다
  if (scripts) engine.call('script.allow', {on: true});
  message.textContent = '';
  start.hidden = false;
  state.ready = true;
  start.focus();
  start.addEventListener('click', () => {
    cover.hidden = true;
    canvas.focus();
    try {
      engine.call('play.start', {mode: scripts ? 'game' : 'walk'});
      if (scripts) {  // 도는 게임에 입력과 2D 화면을 붙인다
        const options = {engine, canvas, uiRoot: $('ui'), project: {manifest, read: (p: string) => zip.read(p)},
          onError: (e: {message: string; file?: string; line?: number}) => {
            const text = `${e.file ? `${e.file}:${e.line ?? '?'} ` : ''}${e.message}`;
            state.errors.push(text);
            console.error(text);
          }};
        startGame(options);
      }
      state.mode = scripts ? 'game' : 'walk';
      state.playing = true;
    } catch (e) {
      fail(e as Error);
    }
  }, {once: true});
}

function fail(e: Error): void {
  console.error(e);
  state.errors.push(e.message);
  cover.hidden = false;
  start.hidden = true;
  message.textContent = e.message;
}

boot().catch(fail);
