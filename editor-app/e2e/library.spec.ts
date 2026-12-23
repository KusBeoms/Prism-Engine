// 에셋 창의 재질 라이브러리: 찾기 → 미리보기 → 받을 크기 → 받기 → 노드에 입히기. 바깥 서버 대신 작은 데이터셋을 답한다.
import {mkdirSync, writeFileSync} from 'node:fs';
import * as path from 'node:path';
import {pathToFileURL} from 'node:url';
import {test, expect, type Page} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

const BASE = 'https://huggingface.co/datasets/kusbeoms/prism-material-library/resolve/main/';
const mats = [
  {id: 'red_brick', name: 'Red Brick', category: 'Brick/Wall', tags: ['brick', 'red'], rgb: [181, 69, 44]},
  {id: 'grass', name: 'Grass', category: 'Ground/Grass', tags: ['lawn'], rgb: [60, 140, 50]},
];

/** 2×2 TGA */
const tga = (rgb: number[]) => Buffer.concat([Buffer.from([0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 0, 32, 8]),
  ...Array.from({length: 4}, () => Buffer.from([rgb[2], rgb[1], rgb[0], 255]))]);

function dataset(): Map<string, Buffer> {
  const files = new Map<string, Buffer>();
  for (const m of mats) {
    files.set(`${m.id}/${m.id}_diff.tga`, tga(m.rgb));
    files.set(`${m.id}/${m.id}_arm.tga`, tga([255, 204, 0]));
  }
  files.set('material-index.jsonl', Buffer.from(mats.map((m) => JSON.stringify({id: m.id, name: m.name, category: m.category, tags: m.tags,
    source: `https://polyhaven.com/a/${m.id}`, textures: {baseColor: [`${m.id}/${m.id}_diff.tga`], packedARM: [`${m.id}/${m.id}_arm.tga`]}})).join('\n')));
  // 미리보기(바탕색 그림)는 이미 받으므로 남는 것은 ARM 한 장이다
  files.set('manifest.json', Buffer.from(JSON.stringify({materials: mats.map((m) => ({id: m.id,
    files: [{filename: `${m.id}_diff.tga`, size: 1048576}, {filename: `${m.id}_arm.tga`, size: 2097152}]}))})));
  return files;
}

/** 네이티브 엔진은 curl로 받으므로 폴더를 가리키고, 웹 엔진은 페이지의 요청을 가로챈다 */
async function serve(page: Page): Promise<void> {
  const files = dataset();
  if (await page.evaluate(() => (globalThis as any).prismEditor.engine.kind) === 'native') {
    const dir = path.join(newUserData(), 'dataset');
    for (const [name, body] of files) {
      mkdirSync(path.dirname(path.join(dir, name)), {recursive: true});
      writeFileSync(path.join(dir, name), body);
    }
    await call(page, 'texlib.configure', {base_url: `${pathToFileURL(dir).href}/`});
    return;
  }
  await page.route(`${BASE}**`, (r) => {
    const body = files.get(r.request().url().slice(BASE.length));
    return r.fulfill({status: body ? 200 : 404, headers: {'access-control-allow-origin': '*'}, body: body ?? 'no'});
  });
}

test('재질 라이브러리: 찾고, 크기를 보고, 받아서 입힌다', async () => {
  const {app, page} = await launch(newUserData());
  const outside: string[] = [];
  page.on('request', (r) => {if (r.url().startsWith('https:')) outside.push(r.url());});
  await serve(page);
  await call(page, 'scene.create', {name: '벽', shape: 'box'});
  expect(outside).toEqual([]);  // 열기 전에는 바깥에 묻지 않는다

  await page.locator('.pr-asset-source button', {hasText: '재질 라이브러리'}).click();
  const lib = page.locator('.pr-lib');
  await expect(lib.locator('.pr-asset-tile')).toHaveCount(2);
  await expect(lib.locator('.pr-asset-thumb.map')).toHaveCount(2);

  await lib.locator('.pr-search').fill('brick');
  await expect(lib.locator('.pr-asset-tile')).toHaveCount(1);
  await lib.locator('.pr-asset-tile', {hasText: 'Red Brick'}).click();
  const act = lib.locator('.pr-lib-detail button').first();
  await expect(act).toHaveText(/받기 \(2(\.0)? MB\)/);
  await shot(page, 'editor-library.png');

  await act.click();
  await expect(act).toHaveText('고른 노드에 입히기');
  await act.click();
  const made = ((await call(page, 'asset.list', {kind: 'material'})) as {items: {id: string; name: string}[]}).items.find((m) => m.name === 'Red Brick');
  expect(made).toBeTruthy();
  // ARM 그림은 거칠기·가림 그림 칸에 들어간다 (금속이 아니면 금속도 칸은 빈다)
  const got = await call(page, 'material.get', {id: made!.id}) as {roughness: number; roughness_map: string; ao_map: string; metallic_map: string};
  expect([got.roughness, got.roughness_map, got.ao_map, got.metallic_map]).toEqual([1, 'texlib/red_brick/red_brick_arm.tga', 'texlib/red_brick/red_brick_arm.tga', '']);
  const used = await call(page, 'asset.usages', {id: made!.id}) as {nodes: {name: string}[]};
  expect(used.nodes.map((n) => n.name)).toEqual(['벽']);

  // 내 에셋으로 가면 그 재질 타일이 골라져 있다
  await lib.locator('button', {hasText: '내 에셋에서 보기'}).click();
  await expect(lib).toBeHidden();
  await expect(page.locator('.pr-asset-tile[aria-selected="true"]:visible')).toContainText('Red Brick');
  await expect.poll(() => page.locator('.pr-asset-tile:visible .pr-asset-thumb').first().evaluate((e) => (e as HTMLElement).style.backgroundImage)).toContain('url(');  // 받은 바탕 그림이 타일에 보인다
  await shot(page, 'editor-library-mine.png');
  await app.close();
});
