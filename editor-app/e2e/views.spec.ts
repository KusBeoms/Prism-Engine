// 3단계 전용 창: 타임라인(애니메이션), 셀 지도(도시), 성능 그래프(성능). 모두 엔진 명령만 부른다.
import {test, expect} from '@playwright/test';
import {call, isSoft, launch, newUserData, shot} from './helpers.js';

test('타임라인·셀 지도·성능 그래프', async () => {
  const {app, page} = await launch(newUserData());
  await call(page, 'city.new', {from: 'sample'});  // 셀 지도에 보일 것
  // 성능 그래프: 숫자 판 다섯 개와 프레임 막대
  await page.locator('.pr-workspaces button', {hasText: '성능'}).click();
  await expect(page.locator('.dv-tab', {hasText: '성능 그래프'}).first()).toBeVisible();
  await expect(page.locator('.pr-tile')).toHaveCount(5);
  await shot(page, 'editor-stage3-perf-graph.png');

  // 셀 지도: 셀 수가 보이고, 셀을 내리면 올린 셀 수가 준다
  await page.locator('.pr-workspaces button', {hasText: '도시'}).click();
  await page.locator('.dv-tab', {hasText: '셀 지도'}).first().click();
  const cells = await call(page, 'world.cells') as {cells: {key: string; state: string}[]};
  expect(cells.cells.length).toBeGreaterThan(0);
  const stats = page.locator('.pr-panel-toolbar .pr-badge', {hasText: '올림'}).first();
  await expect(stats).toContainText('셀');
  await shot(page, 'editor-stage3-cell-map.png');

  // 충돌 층: 층을 더하고 표의 칸을 끄면 두 층이 지나간다
  await page.evaluate(() => (globalThis as any).prismEditor.dock.api.addPanel(
    {id: 'f-physics', component: 'f-physics', title: '물리', floating: {width: 460, height: 480}}));
  await page.getByPlaceholder('층 이름').fill('유령');
  await page.getByRole('button', {name: '층 더하기', exact: true}).click();
  const pair = page.locator('.pr-layer-table input[title="유령 · 기본"]');
  await expect(pair).toBeChecked();
  await pair.uncheck();
  const layers = async () => await call(page, 'physics.layer.list') as {layers: string[]; off: string[][]};
  await expect.poll(async () => (await layers()).off).toEqual([['유령', '기본']]);
  await shot(page, 'editor-physics-layers.png');
  await call(page, 'edit.undo');
  await expect(pair).toBeChecked();
  await page.evaluate(() => (globalThis as any).prismEditor.dock.api.getPanel('f-physics').api.close());

  // 타임라인: 상자를 애니메이터로 만들고, 눈금을 누르면 재생 헤드가 그 시각으로
  await page.locator('.pr-workspaces button', {hasText: '애니메이션'}).click();
  await page.locator('.dv-tab', {hasText: '타임라인'}).first().click();
  const made = await call(page, 'scene.create', {name: '움직이는 상자', shape: 'box'}) as {id: number};
  await call(page, 'selection.set', {ids: [made.id], mode: 'replace'});
  await page.locator('button', {hasText: '애니메이터 만들기'}).click();
  await expect(page.locator('.pr-panel-toolbar .pr-badge', {hasText: '클립'})).toBeVisible();
  const canvas = page.locator('.pr-panel:has(button:text("키 찍기")) canvas.pr-graph');
  const box = (await canvas.boundingBox())!;
  await page.mouse.click(box.x + 72 + (box.width - 84) / 2.2 * 0.5, box.y + 10);  // 0.5초쯤
  const info = await call(page, 'anim.info') as {time: number};
  expect(info.time).toBeGreaterThan(0);
  // 사건: 이름을 적고 두면 재생 헤드 자리에 생기고, 한 번 더 누르면 지워진다. 시작할 때 재생할 클립도 고른다
  type Info = {clips: {name: string; events: {time: number; name: string}[]}[]; autoplay: string};
  const anim = async () => await call(page, 'anim.info') as Info;
  await page.getByPlaceholder('사건 이름').fill('step');
  await page.locator('button', {hasText: '사건 두기'}).click();
  await expect.poll(async () => (await anim()).clips[0]!.events.map((e) => e.name)).toEqual(['step']);
  await page.locator('select[title*="autoplay"]').selectOption({index: 1});
  await expect.poll(async () => (await anim()).autoplay).toBe((await anim()).clips[0]!.name);
  await shot(page, 'editor-stage3-timeline.png');
  await page.locator('button', {hasText: '사건 두기'}).click();
  await expect.poll(async () => (await anim()).clips[0]!.events.length).toBe(0);
  await app.close();
});

/** 삼각형 하나와 표정 하나('웃음': 셋째 정점이 위로 1), 1초짜리 표정 동작이 든 glTF */
function faceGltf(): string {
  const bin = Buffer.concat([Buffer.from(new Float32Array([0, 0, 0, 1, 0, 0, 0, 2, 0]).buffer), Buffer.from(new Float32Array([0, 0, 0, 0, 0, 0, 0, 1, 0]).buffer),
    Buffer.from(new Float32Array([0, 1]).buffer), Buffer.from(new Float32Array([0, 1]).buffer)]);
  const view = (byteOffset: number, byteLength: number) => ({buffer: 0, byteOffset, byteLength});
  const acc = (bufferView: number, count: number, type: string, extra = {}) => ({bufferView, componentType: 5126, count, type, ...extra});
  return JSON.stringify({asset: {version: '2.0'}, scene: 0, scenes: [{nodes: [0]}], nodes: [{name: '사람', children: [1]}, {name: '얼굴', mesh: 0}],
    meshes: [{weights: [0], extras: {targetNames: ['웃음']}, primitives: [{attributes: {POSITION: 0}, targets: [{POSITION: 1}]}]}],
    animations: [{name: '말하기', samplers: [{input: 2, output: 3}], channels: [{sampler: 0, target: {node: 1, path: 'weights'}}]}],
    accessors: [acc(0, 3, 'VEC3', {min: [0, 0, 0], max: [1, 2, 0]}), acc(1, 3, 'VEC3'), acc(2, 2, 'SCALAR', {min: [0], max: [1]}), acc(3, 2, 'SCALAR')],
    bufferViews: [view(0, 36), view(36, 36), view(72, 8), view(80, 8)],
    buffers: [{byteLength: 88, uri: `data:application/octet-stream;base64,${bin.toString('base64')}`}]});
}

test('상태 기계와 표정 창', async () => {
  const {app, page} = await launch(newUserData());
  await page.locator('.pr-workspaces button', {hasText: '애니메이션'}).click();
  const made = await page.evaluate((text) => {
    const e = (globalThis as any).prismEditor.engine;
    const path = `${e.fsRoot ?? ''}/face.gltf`;
    e.fs.writeFile(path, new TextEncoder().encode(text));
    return e.call('file.import', {path});
  }, faceGltf()) as {id: number};
  await call(page, 'selection.set', {ids: [made.id], mode: 'replace'});

  // 표정: 숫자 칸으로 바꾸고, 되돌리고, 키로 찍는다
  await page.locator('.dv-tab', {hasText: '표정'}).first().click();
  const smile = page.getByLabel('웃음 값');
  const value = async () => (await call(page, 'morph.info', {id: made.id}) as {morphs: {value: number}[]}).morphs[0]!.value;
  await smile.fill('0.6');
  await smile.press('Enter');
  await expect.poll(value).toBeCloseTo(0.6, 3);
  await shot(page, 'editor-face.png');
  await page.locator('button', {hasText: '모두 0으로'}).click();
  await expect.poll(value).toBe(0);
  await call(page, 'edit.undo');
  await expect(smile).toHaveValue('0.6');
  await page.locator('button', {hasText: '표정 키 찍기'}).click();
  type Clips = {clips: {key_times: number[]}[]};
  await call(page, 'anim.time.set', {id: made.id, time: 0.5});
  await expect.poll(value).toBeCloseTo(0.8, 1);
  expect((await call(page, 'anim.info', {id: made.id}) as Clips).clips[0]!.key_times).toContain(0);

  // 상태 기계: 만들고, 상태와 값을 더하고, 그림에서 전환을 잇는다
  type Graph = {graph: {params: {name: string}[]; layers: {states: {name: string; x?: number}[]; transitions: {from: string; to: string; when?: {param: string}[]; exit?: number}[]}[]}; now: string[]; live: Record<string, number>; error: string};
  const info = async () => await call(page, 'anim.graph.info', {id: made.id}) as Graph;
  await page.locator('.dv-tab', {hasText: '상태 기계'}).first().click();
  await page.locator('button', {hasText: '상태 기계 만들기'}).click();
  await expect.poll(async () => (await info()).graph?.layers[0]!.states.length).toBe(1);
  await page.locator('button', {hasText: '상태 더하기'}).click();
  const name = page.getByLabel('상태 이름');
  await name.fill('놀람');
  await name.press('Enter');
  await expect.poll(async () => (await info()).graph.layers[0]!.states.map((s) => s.name)).toEqual(['말하기', '놀람']);
  await page.locator('.pr-graph-side .pr-component-header', {hasText: '값'}).getByRole('button', {name: '더하기'}).click();
  await expect.poll(async () => (await info()).graph.params.length).toBe(1);
  const canvas = page.locator('.pr-graph-split canvas'), box = (await canvas.boundingBox())!;
  const first: [number, number] = [box.x + 60, box.y + 90], second: [number, number] = [box.x + 250, box.y + 90];
  await page.mouse.click(...first);
  await page.locator('button', {hasText: '전환 잇기'}).click();
  await page.mouse.click(...second);
  await expect.poll(async () => (await info()).graph.layers[0]!.transitions.map((t) => `${t.from}>${t.to}`)).toEqual(['말하기>놀람']);
  await page.locator('.pr-graph-side .pr-component-header', {hasText: '조건'}).getByRole('button', {name: '더하기'}).click();
  await expect.poll(async () => (await info()).graph.layers[0]!.transitions[0]!.when?.length).toBe(1);
  await page.getByLabel('클립이 지난 뒤').fill('');
  await page.getByLabel('클립이 지난 뒤').press('Enter');
  await expect.poll(async () => (await info()).graph.layers[0]!.transitions[0]!.exit).toBeUndefined();
  // 상자를 끌면 자리가 남는다
  await page.mouse.move(...second);
  await page.mouse.down();
  await page.mouse.move(second[0] + 30, second[1] + 20, {steps: 3});
  await page.mouse.up();
  await expect.poll(async () => (await info()).graph.layers[0]!.states[1]!.x).toBeGreaterThan(240);
  expect((await info()).error).toBe('');

  // 플레이 중: 값을 넣으면 상태가 넘어가고 창에 보인다
  await call(page, 'play.start', {mode: 'game'});
  await expect.poll(async () => (await info()).now, {timeout: 60_000}).toEqual(['말하기']);
  const live = page.getByLabel('값 지금');
  await live.fill('1');
  await live.press('Enter');
  await expect.poll(async () => Object.values((await info()).live)).toEqual([1]);
  if (isSoft) await call(page, 'play.step', {frames: 30});  // 한 장에 몇 초가 걸리는 곳에서는 게임 시간만 넘긴다
  await expect.poll(async () => (await info()).now, {timeout: 60_000}).toEqual(['놀람']);
  await expect(page.locator('.pr-badge', {hasText: '도는 중: 놀람'})).toBeVisible();
  await shot(page, 'editor-anim-graph.png');
  await call(page, 'play.stop');
  await app.close();
});
