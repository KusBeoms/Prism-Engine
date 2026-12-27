// AI가 경로로 부른 모델 가져오기: 디스크에서 모델과 딸린 파일을 모으고(main), 엔진 FS에 놓고(page), MCP 다리로 부른다
import {describe, expect, it} from 'vitest';
import {mkdirSync, mkdtempSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {readModel} from '../src/main/model-files.js';
import {makeEngine, type EngineFs} from '../src/app/engine.js';
import {browserPlatform, type Platform} from '../src/app/platform.js';
import {Documents} from '../src/app/documents.js';
import {handleCallAsync} from '../src/app/mcp.js';
import type {NativeCommandInfo} from '../../editor/native-bridge.js';

/** 임시 폴더에 파일들을 만든다 */
function disk(files: Record<string, string | Buffer>): string {
  const dir = mkdtempSync(path.join(tmpdir(), 'prism-model-'));
  for (const [rel, body] of Object.entries(files)) {
    mkdirSync(path.dirname(path.join(dir, rel)), {recursive: true});
    writeFileSync(path.join(dir, rel), body);
  }
  return dir;
}
/** 엔진 안에 담길 자리(디스크의 폴더 모양 그대로) */
const inside = (p: string) => p.replace(/^([a-z]):/i, '$1').split(path.sep).filter(Boolean).join('/');
/** dir 안의 어느 파일들이 담겼는가 */
const got = async (dir: string, model: string) => {
  const set = await readModel(path.join(dir, model), false);
  expect(set.name).toBe(inside(path.join(dir, model)));
  return set.files.map((f) => f.rel.replace(`${inside(dir)}/`, '')).sort();
};

const gltf = (o: object) => JSON.stringify({asset: {version: '2.0'}, ...o});
function glb(json: string): Buffer {
  const head = Buffer.alloc(20);
  head.write('glTF');
  head.writeUInt32LE(2, 4);
  head.writeUInt32LE(20 + json.length, 8);
  head.writeUInt32LE(json.length, 12);
  head.write('JSON', 16);
  return Buffer.concat([head, Buffer.from(json)]);
}

describe('모델과 딸린 파일 읽기 (readModel)', () => {
  it('glTF·GLB: 버퍼와 그림을 옆 폴더, 위 폴더, %xx 이름까지 따라가고 가리키지 않은 파일은 읽지 않는다', async () => {
    const json = gltf({buffers: [{uri: 'car.bin'}, {uri: 'data:application/octet-stream;base64,AAAA'}],
      images: [{uri: 'tex/%EB%B2%BD%20%EB%8F%8C.png'}, {uri: '../shared/n.jpg'}, {uri: 'none.png'}, {uri: '../secret.txt'}, {bufferView: 0}]});
    const dir = disk({'m/car.gltf': json, 'm/car.glb': glb(json), 'm/car.bin': 'b', 'm/tex/벽 돌.png': 'p', 'shared/n.jpg': 'j', 'secret.txt': 's', 'm/other.png': 'o'});
    expect(await got(dir, 'm/car.gltf')).toEqual(['m/car.bin', 'm/car.gltf', 'm/tex/벽 돌.png', 'shared/n.jpg'].sort());
    expect(await got(dir, 'm/car.glb')).toEqual(['m/car.bin', 'm/car.glb', 'm/tex/벽 돌.png', 'shared/n.jpg'].sort());
  });
  it('OBJ: .mtl과 그 안의 바탕색 그림. 절대 경로로 적힌 그림은 그 자리에 둔다', async () => {
    const dir = disk({'a.png': 'a', 'tex/b.png': 'b', 'box.obj': '# mtllib no.mtl\nmtllib box.mtl\r\nv 0 0 0\n'});
    const abs = path.join(dir, 'a.png').split(path.sep).join('/');
    writeFileSync(path.join(dir, 'box.mtl'), `newmtl m\nmap_Kd -s 1 1 1 tex/b.png\nnewmtl n\n\tmap_Kd ${abs}\n`);
    const rels = (await readModel(path.join(dir, 'box.obj'), false)).files.map((f) => f.rel);
    const at = inside(dir);
    expect(rels).toEqual([`${at}/box.obj`, `${at}/box.mtl`, `${at}/tex/b.png`, abs.startsWith('/') ? abs : `${at}/${abs}`]);
  });
  it('FBX·DAE·3DS·USDA: 다른 컴퓨터의 경로로 적힌 그림은 엔진처럼 모델 옆과 textures에서 찾는다', async () => {
    const len = (s: string) => {const b = Buffer.alloc(4); b.writeUInt32LE(Buffer.byteLength(s)); return Buffer.concat([Buffer.from('S'), b, Buffer.from(s)]);};
    const dir = disk({'textures/피부.png': 'p', 'cloth.jpeg': 'c', 'ball.PNG': 'b', 'unused.png': 'u',
      'man.fbx': Buffer.concat([Buffer.from('Kaydara FBX Binary  \0'), len('C:\\Users\\artist\\피부.png'), len('..\\old\\cloth.jpg'), Buffer.from('xyz')]),
      'man.dae': '<image id="i"><init_from>file:///home/artist/%ED%94%BC%EB%B6%80.png</init_from></image>',
      'man.3ds': Buffer.concat([Buffer.from([0, 0xa3, 15, 0, 0, 0]), Buffer.from('ball.PNG\0')]),
      'man.usda': '#usda 1.0\nasset inputs:file = @./textures/피부.png@\n'});
    expect(await got(dir, 'man.fbx')).toEqual(['cloth.jpeg', 'man.fbx', 'textures/피부.png']);
    expect(await got(dir, 'man.dae')).toEqual(['man.dae', 'textures/피부.png']);
    expect(await got(dir, 'man.3ds')).toEqual(['ball.PNG', 'man.3ds']);
    expect(await got(dir, 'man.usda')).toEqual(['man.usda', 'textures/피부.png']);
  });
  it('없는 파일, 폴더, 모르는 형식, 상대 경로, 너무 큰 파일은 까닭을 말한다', async () => {
    const dir = disk({'a.stl': 'solid', 'note.txt': 'x', 'd.glb/x': 'x', 'big.gltf': gltf({buffers: [{uri: 'big.bin'}], images: [{uri: 'big.png'}]}), 'big.bin': 'x'.repeat(200), 'big.png': 'x'.repeat(200)});
    const fail = (p: string, limit?: {model: number; images: number}) => readModel(p, false, limit).then(() => '됨', (e: Error) => e.message);
    expect(await fail(path.join(dir, 'no.glb'))).toContain('파일이 없음');
    expect(await fail(path.join(dir, 'd.glb'))).toContain('폴더');
    expect(await fail(path.join(dir, 'note.txt'))).toContain('가져올 수 없는 형식: note.txt');
    expect(await fail('a.stl')).toContain('절대 경로');
    expect(await fail(path.join(dir, 'big.gltf'), {model: 150, images: 1000})).toContain('너무 큼: big.gltf의 모양');
    expect(await fail(path.join(dir, 'big.gltf'), {model: 1000, images: 150})).toContain('너무 큼: big.gltf의 그림');
    expect(await fail(path.join(dir, 'a.stl'))).toBe('됨');
  });
  it('네이티브 엔진은 디스크를 바로 읽으므로 있는지만 보고 그 경로를 준다', async () => {
    const dir = disk({'a.glb': 'x'}), file = path.join(dir, 'a.glb');
    expect(await readModel(file, true)).toEqual({path: file, name: 'a.glb', files: [], placed: file});
    await expect(readModel(path.join(dir, 'b.glb'), true)).rejects.toThrow('파일이 없음');
  });
});

describe('AI의 file_import (MCP 다리 → Documents → 엔진)', () => {
  const cmd = (name: string, extra = {}): NativeCommandInfo => ({name, description: name, plugin: 'p', schema: {type: 'object', properties: {}, ...extra} as NativeCommandInfo['schema']});
  function setup(platform: Partial<Platform> | null = null, enabled = true) {
    const files = new Map<string, Uint8Array>(), calls: [string, unknown, string | undefined][] = [], reads: string[] = [];
    const fs = {mkdirTree() {}, writeFile: (p: string, d: Uint8Array) => void files.set(p, d)} as unknown as EngineFs;
    const engine = makeEngine({
      list: () => [cmd('file.import'), cmd('file.open'), cmd('mcp.status', {'x-readonly': true})],
      call(name, args, origin) {
        if (name === 'mcp.status') return {ok: true, result: {enabled}};
        calls.push([name, args, origin]);
        return enabled ? {ok: true, result: {id: 7}} : {ok: false, error: 'MCP가 꺼져 있음'};
      },
    }, fs, () => '');
    const docs = new Documents(engine, (platform ?? {readModel: async (p: string) => {reads.push(p); return readModel(p, false);}}) as Platform, () => {});
    const ask = (tool: string, args: unknown, readOnly = false) => handleCallAsync(engine, readOnly, {type: 'call', id: 1, tool, args},
      {guard: (c, a) => docs.mcpGuard(c, a), prepare: (c, a) => docs.mcpArgs(c, a)});
    return {files, calls, reads, ask};
  }

  it('디스크의 모델과 그림을 엔진 FS에 두고 나머지 인자는 그대로 file.import를 부른다', async () => {
    const {files, calls, ask} = setup();
    const dir = disk({'m/a.gltf': gltf({images: [{uri: '../t/a.png'}]}), 't/a.png': 'p'}), file = path.join(dir, 'm', 'a.gltf');
    expect(await ask('file_import', {path: file, unit: 'cm'})).toMatchObject({ok: true, result: {id: 7}});
    expect(calls).toEqual([['file.import', {path: `/import/1/${inside(file)}`, unit: 'cm'}, 'mcp']]);
    expect([...files.keys()]).toEqual([`/import/1/${inside(file)}`, `/import/1/${inside(dir)}/t/a.png`]);
  });
  it('못 읽으면 까닭으로 답하고 엔진을 부르지 않는다', async () => {
    const {calls, ask} = setup();
    expect(await ask('file_import', {path: '/no/such.glb'})).toMatchObject({ok: false, error: expect.stringContaining('파일이 없음')});
    expect(calls).toEqual([]);
  });
  it('읽기만이거나 MCP가 꺼져 있으면 디스크를 읽지 않고, 다른 file 도구는 그대로 막힌다', async () => {
    const on = setup(), off = setup(null, false);
    expect(await on.ask('file_import', {path: '/a.glb'}, true)).toMatchObject({ok: false, error: expect.stringContaining('읽기 전용')});
    expect(await off.ask('file_import', {path: '/a.glb'})).toMatchObject({ok: false, error: expect.stringContaining('꺼져')});
    expect(await on.ask('file_open', {path: '/a.prism'})).toMatchObject({ok: false, error: expect.stringContaining('파일 메뉴')});
    expect([...on.reads, ...off.reads, ...on.calls]).toEqual([]);
  });
  it('브라우저 판은 디스크를 못 읽는다고 알린다', async () => {
    const {ask, calls} = setup(browserPlatform({storage: {} as Storage, doc: {} as Document}));
    expect(await ask('file_import', {path: '/a.glb'})).toMatchObject({ok: false, error: expect.stringContaining('브라우저 판')});
    expect(calls).toEqual([]);
  });
});
