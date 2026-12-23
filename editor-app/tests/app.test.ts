import {describe, expect, it} from 'vitest';
import {changedTopics, Topics, type ChangeStamp} from '../src/app/topics.js';
import {mkdtempSync, readdirSync, readFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {replaceFile} from '../src/main/atomic-json.js';
import {isInside, openableArgs, resolveAppUrl, sceneWriteTargets} from '../src/main/paths.js';
import {collectSaved, makeEngine, openFileSet, save, saveAs, type EngineFs} from '../src/app/engine.js';
import {browserPlatform, LAYOUT_KEY, type Platform} from '../src/app/platform.js';
import {Documents} from '../src/app/documents.js';
import {defaultSizes} from '../src/app/dock.js';
import {shortcutFor} from '../src/app/shell.js';
import type {NativeCommandApi} from '../../editor/native-bridge.js';

const stamp = (o: Partial<ChangeStamp> = {}): ChangeStamp => ({revision: 1, active: '씬 1', scenes: 1, selection: [],
  history: {position: 0, size: 0}, log: 0, dirty: false, ...o});

describe('변경 토픽', () => {
  it('첫 묶음은 모두, 다음부터는 바뀐 것만 알린다', () => {
    expect(changedTopics(null, stamp())).toEqual(['nodes', 'selection', 'history', 'log', 'document', 'assets']);
    expect(changedTopics(stamp({assets: 1}), stamp({assets: 2}))).toEqual(['assets']);
    expect(changedTopics(stamp(), stamp({selection: [3]}))).toEqual(['selection']);
    expect(changedTopics(stamp(), stamp({revision: 2, history: {position: 1, size: 1}, dirty: true})))
      .toEqual(['nodes', 'history', 'document']);
    expect(changedTopics(stamp(), stamp({active: '씬 2'}))).toEqual(['nodes', 'document']);
    expect(changedTopics(stamp({log: 4}), stamp({log: 5}))).toEqual(['log']);
  });
  it('구독을 끊을 수 있고 구독자 오류가 다른 구독자를 막지 않는다', () => {
    const t = new Topics<{a: number}>();
    const got: number[] = [];
    t.on('a', () => {throw new Error('x');});
    const off = t.on('a', (v) => got.push(v));
    t.emit('a', 1); off(); t.emit('a', 2);
    expect(got).toEqual([1]);
  });
});

describe('main 경로 규칙', () => {
  it('씬 파일과 옆 .assets 폴더에만 쓴다', () => {
    const scene = '/w/city.pscene';
    expect(sceneWriteTargets(scene, 'city.pscene')).toBe(scene);
    expect(sceneWriteTargets(scene, 'city.assets/a.pmesh')).toBe('/w/city.assets/a.pmesh');
    expect(sceneWriteTargets(scene, 'other.pscene')).toBeNull();
    expect(sceneWriteTargets(scene, '../x')).toBeNull();
    expect(sceneWriteTargets(scene, 'city.assets/../../etc')).toBeNull();
    expect(sceneWriteTargets(scene, 'evil.assets/a')).toBeNull();
    expect(sceneWriteTargets('/w/city.prism', 'city.prism')).toBe('/w/city.prism');
    expect(sceneWriteTargets('/w/city.prism', 'city.assets/a.pmesh')).toBeNull();  // 프로젝트는 파일 하나뿐
    expect(isInside('/a/b', '/a/b/c')).toBe(true);
    expect(isInside('/a/b', '/a/bc')).toBe(false);
  });
  it('운영체제가 넘긴 인자에서 여는 파일만 고른다', () => {
    expect(openableArgs(['app', '--flag=x.prism', 'a.prism', '/b/c.PSCENE', 'd.txt', 'file:///e%20f.prism', 'file://bad host/x.prism'], '/w'))
      .toEqual(['/w/a.prism', '/b/c.PSCENE', '/e f.prism']);
  });
  it('쓰다가 실패하면 있던 파일이 그대로 남는다', async () => {
    const dir = mkdtempSync(path.join(tmpdir(), 'prism-replace-'));
    const file = path.join(dir, 'a.prism');
    await replaceFile(file, new Uint8Array([1, 2]));
    await replaceFile(file, new Uint8Array([3]));
    expect([...readFileSync(file)]).toEqual([3]);
    await expect(replaceFile(file, {from: path.join(dir, '없음')})).rejects.toThrow();
    expect([...readFileSync(file)]).toEqual([3]);
    expect(readdirSync(dir)).toEqual(['a.prism']);  // 임시 파일이 남지 않는다
  });
  it('prism://app/ 주소를 페이지·엔진 폴더 안 파일로만 바꾼다', () => {
    expect(resolveAppUrl('prism://app/', '/p', '/e')).toBe('/p/index.html');
    expect(resolveAppUrl('prism://app/app.js', '/p', '/e')).toBe('/p/app.js');
    expect(resolveAppUrl('prism://app/engine/prism_viewer.wasm', '/p', '/e')).toBe('/e/prism_viewer.wasm');
    expect(resolveAppUrl('prism://app/../secret', '/p', '/e')).toBe('/p/secret');  // URL이 ..을 먼저 접는다
    expect(resolveAppUrl('prism://app/engine/..%2fsecret', '/p', '/e')).toBeNull();
    expect(resolveAppUrl('prism://other/x', '/p', '/e')).toBeNull();
  });
});

function fakeFs(): EngineFs & {files: Map<string, Uint8Array>} {
  const files = new Map<string, Uint8Array>();
  const dirs = new Set<string>(['/']);
  return {
    files,
    mkdirTree(p) {let cur = ''; for (const part of p.split('/').filter(Boolean)) dirs.add((cur += `/${part}`));},
    writeFile(p, d) {files.set(p, d);},
    readFile(p) {const f = files.get(p); if (!f) throw new Error(`없음 ${p}`); return f;},
    readdir(p) {
      const names = new Set<string>();
      for (const k of [...files.keys(), ...dirs]) if (k.startsWith(`${p}/`)) names.add(k.slice(p.length + 1).split('/')[0]);
      return [...names];
    },
    isDir: (p) => dirs.has(p),
    exists: (p) => dirs.has(p) || files.has(p),
    stamp: (p) => `${files.get(p)!.length}:${[...files.keys()].indexOf(p)}`,
  };
}

describe('열기·저장 (엔진 FS 거울)', () => {
  const enc = (s: string) => new TextEncoder().encode(s);
  it('고른 파일을 엔진 FS에 내려 file.open으로 열고, 저장하면 씬과 에셋 폴더를 모은다', () => {
    const fs = fakeFs();
    const calls: [string, unknown][] = [];
    const api: NativeCommandApi = {
      list: () => [],
      call(name, args) {
        calls.push([name, args]);
        const path = (args as {path?: string}).path;
        if (name === 'file.save' || name === 'file.save.as') {
          fs.writeFile(path!, enc('{"saved":true}'));
          const dir = path!.replace(/\.pscene$/, '.assets');
          fs.mkdirTree(dir);
          fs.writeFile(`${dir}/m.pmesh`, enc('mesh'));
        }
        return {ok: true, result: {}};
      },
    };
    const engine = makeEngine(api, fs, () => '');
    const doc = openFileSet(engine, {path: '/home/me/city.pscene', name: 'city.pscene',
      files: [{rel: 'city.pscene', bytes: enc('{}')}, {rel: 'city.assets/a.pmesh', bytes: enc('a')}]});
    expect(calls[0]).toEqual(['file.open', {path: doc.enginePath}]);
    expect(fs.files.get(doc.enginePath.replace('city.pscene', 'city.assets/a.pmesh'))).toBeDefined();
    const saved = save(engine, doc).map((f) => f.rel).sort();
    expect(saved).toEqual(['city.assets/a.pmesh', 'city.assets/m.pmesh', 'city.pscene']);
    const as = saveAs(engine, 'C:\\maps\\new.pscene');
    expect(as.doc.name).toBe('new.pscene');
    expect(as.files.map((f) => f.rel).sort()).toEqual(['new.assets/m.pmesh', 'new.pscene']);
    expect(collectSaved(engine, as.doc.enginePath)).toHaveLength(2);
    expect(() => openFileSet(engine, {path: 'x', name: 'x.pscene', files: [{rel: '../x', bytes: enc('')}]})).toThrow();
  });
  it('프로젝트는 파일 하나로 오가고, 든 씬 모두가 그 문서다. 화면 스크립트는 막아 둔다', async () => {
    const fs = fakeFs();
    let scenes: {name: string; path: string}[] = [], active = '씬 1', saves = 0;
    const calls: string[] = [];
    const engine = makeEngine({list: () => [], call(name, args) {
      calls.push(name);
      const p = (args as {path?: string}).path;
      if (name === 'file.open') {scenes = [{name: '가', path: p!}, {name: '나', path: p!}]; active = '가';}
      if (name === 'file.save') fs.writeFile(p!, new Uint8Array(10 + ++saves));
      if (name === 'scene.tree') return {ok: true, result: {scene: active}};
      if (name === 'file.status') return {ok: true, result: {scenes}};
      if (name === 'ui.get') return {ok: true, result: {screens: [{name: 'hud'}]}};
      return {ok: true, result: {}};
    }}, fs, () => '');
    const wrote: [string, string[]][] = [];
    const set = {path: '/w/a.prism', name: 'a.prism', files: [{rel: 'a.prism', bytes: enc('PK')}]};
    const platform = {kind: 'electron', pickOpen: async () => set,
      writeFiles: async (t: string, f: {rel: string}[]) => {wrote.push([t, f.map((x) => x.rel)]);}} as unknown as Platform;
    const docs = new Documents(engine, platform, () => {});
    expect(await docs.open()).toBe(true);
    expect(calls).not.toContain('ui.root.set');  // 2D 화면은 엔진이 파일에서 연다
    expect(engine.scriptsBlocked).toBe(true);
    active = '나';
    expect(docs.title(false)).toContain('a.prism');
    active = '새 씬';                              // 파일이 없는 새 씬도 연 프로젝트에 들어간다
    expect(await docs.save()).toBe(true);
    expect(await docs.syncSaved()).toBeNull();
    expect(wrote).toEqual([['/w/a.prism', ['a.prism']]]);
  });
  it('실패한 명령은 CommandError로 던진다', () => {
    const engine = makeEngine({list: () => [], call: () => ({ok: false, error: '안 됨'})}, fakeFs(), () => '');
    expect(() => engine.call('edit.undo')).toThrow('edit.undo: 안 됨');
    expect(engine.poll()).toBeNull();
  });
});

describe('브라우저 판 Platform과 기본 배치', () => {
  it('배치를 localStorage에 쓰고 읽는다. 깨진 값은 null', async () => {
    const p = browserPlatform({storage: localStorage, doc: document});
    expect(await p.loadLayout()).toBeNull();
    await p.saveLayout({version: 1, dock: {a: 1}});
    expect(await p.loadLayout()).toEqual({version: 1, dock: {a: 1}});
    localStorage.setItem(LAYOUT_KEY, '{깨짐');
    expect(await p.loadLayout()).toBeNull();
  });
  it('기본 배치는 사진 3의 비율이고 최소 크기를 지킨다', () => {
    expect(defaultSizes(1920, 1000)).toEqual({left: 442, right: 538, bottom: 260});
    expect(defaultSizes(800, 400)).toEqual({left: 220, right: 300, bottom: 160});
  });
  it('단축키', () => {
    const k = (key: string, o: Partial<KeyboardEventInit> = {}) => shortcutFor(new KeyboardEvent('keydown', {key, ...o}));
    expect(k('z', {ctrlKey: true})).toBe('edit.undo');
    expect(k('Z', {metaKey: true, shiftKey: true})).toBe('edit.redo');
    expect(k('s', {ctrlKey: true, shiftKey: true})).toBe('file.saveAs');
    expect(k('s')).toBeNull();
  });
});

describe('누가 저장해도 운영체제 파일에 쓴다 (Documents.syncSaved)', () => {
  const enc = (s: string) => new TextEncoder().encode(s);
  const setup = () => {
    const fs = fakeFs();
    let body = '{"v":1}';
    const api: NativeCommandApi = {
      list: () => [],
      call(name, args) {
        if (name === 'scene.tree') return {ok: true, result: {scene: 'city'}};
        const path = (args as {path?: string}).path;
        if (name === 'file.save' && path) fs.writeFile(path, enc(body));
        return {ok: true, result: {}};
      },
    };
    const engine = makeEngine(api, fs, () => '');
    const writes: {target: string; rels: string[]}[] = [];
    const set = {path: '/home/me/city.pscene', name: 'city.pscene', files: [{rel: 'city.pscene', bytes: enc('{"v":0}')}]};
    const platform = {
      pickOpen: async () => set,
      writeFiles: async (target: string, files: {rel: string}[]) => {writes.push({target, rels: files.map((f) => f.rel)});},
    } as unknown as Platform;
    const docs = new Documents(engine, platform, () => {});
    return {fs, engine, docs, writes, setBody: (b: string) => {body = b;}};
  };

  it('메뉴 밖(MCP, 명령 찾기)에서 엔진이 거울에 저장하면 한 번만 디스크에 쓴다', async () => {
    const {engine, docs, writes, setBody} = setup();
    await docs.open();
    expect(await docs.syncSaved()).toBeNull();
    expect(writes).toEqual([]);  // 열자마자는 쓸 것이 없다
    const path = docs.current()!.enginePath;
    setBody('{"v":2}');
    engine.callAs('file.save', {path}, 'mcp');
    expect(await docs.syncSaved()).toBeNull();
    expect(writes).toEqual([{target: '/home/me/city.pscene', rels: ['city.pscene']}]);
    expect(await docs.syncSaved()).toBeNull();
    expect(writes).toHaveLength(1);
  });

  it('MCP의 file.* 는 사람이 연 씬을 경로 없이 저장하는 것만 통과', async () => {
    const {docs} = setup();
    expect(docs.mcpGuard('file.save', {})).toContain('다른 이름으로 저장');  // 아직 연 파일이 없다
    expect(docs.mcpGuard('scene.create', {})).toBeNull();
    await docs.open();
    expect(docs.mcpGuard('file.save', {})).toBeNull();
    expect(docs.mcpGuard('file.save', {path: '/home/me/other.pscene'})).toContain('파일 메뉴');
    expect(docs.mcpGuard('file.open', {path: '/home/me/city.pscene'})).toContain('파일 메뉴');
    expect(docs.mcpGuard('file.import', {path: '/home/me/a.glb'})).toContain('파일 메뉴');
  });
});

describe('모델 가져오기 (Documents.importModel)', () => {
  it('고른 파일들을 엔진 FS 한 폴더에 내리고 주 파일을 file.import로 가져온다', async () => {
    const fs = fakeFs();
    const calls: [string, unknown][] = [];
    const engine = makeEngine({list: () => [], call(name, args) {calls.push([name, args]); return {ok: true, result: {}};}}, fs, () => '');
    const enc = (s: string) => new TextEncoder().encode(s);
    const platform = {pickImport: async () => ({path: '/m/car.gltf', name: 'car.gltf',
      files: [{rel: 'car.gltf', bytes: enc('{}')}, {rel: 'car.bin', bytes: enc('b')}]})} as unknown as Platform;
    const docs = new Documents(engine, platform, () => {});
    expect(await docs.importModel()).toBe(true);
    expect(calls.at(-1)).toEqual(['file.import', {path: '/import/1/car.gltf'}]);
    expect(fs.files.get('/import/1/car.bin')).toBeDefined();
  });
});
