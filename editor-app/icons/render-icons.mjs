// 로고(logo.svg) 하나에서 앱 아이콘을 만든다. 맥에서 돌린다(iconutil).  node icons/render-icons.mjs
//   icon.icns  맥: 1024 판에 824짜리 둥근 네모(애플 아이콘 격자)
//   icon.ico   윈도우: 설치 파일과 앱
//   icon.png   리눅스와 창 아이콘(512)
import {chromium} from '@playwright/test';
import {execFileSync} from 'node:child_process';
import {mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';

const dir = import.meta.dirname;
const paths = readFileSync(path.join(dir, 'logo.svg'), 'utf8').match(/<path[^>]*>/g).join('');
const BACKGROUND = '#ffffff';
/** 1024 판. box는 둥근 네모 한 변, 로고는 그 76%(긴 변 1439 기준).
 * 가운데 (1000, 990)은 테두리의 중심(933, 997)과 무게중심(1061, 996) 사이: 왼쪽 뾰족한 끝 때문에 테두리로만 맞추면 오른쪽으로 쏠려 보인다 */
const art = (box) => {
  const at = (1024 - box) / 2, k = box * 0.76 / 1439;
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024" width="100%" height="100%">
    <rect x="${at}" y="${at}" width="${box}" height="${box}" rx="${box * 0.2247}" fill="${BACKGROUND}"/>
    <g transform="translate(512 512) scale(${k}) translate(-1000 -990)">${paths}</g></svg>`;
};
const browser = await chromium.launch({channel: 'chromium'});
const page = await browser.newPage();
async function png(box, size) {
  await page.setViewportSize({width: size, height: size});
  await page.setContent(`<style>*{margin:0}svg{display:block}</style>${art(box)}`);
  return page.screenshot({omitBackground: true});
}

const tmp = mkdtempSync(path.join(tmpdir(), 'prism-icon-'));
const set = path.join(tmp, 'icon.iconset');
mkdirSync(set);
for (const s of [16, 32, 128, 256, 512]) {
  writeFileSync(path.join(set, `icon_${s}x${s}.png`), await png(824, s));
  writeFileSync(path.join(set, `icon_${s}x${s}@2x.png`), await png(824, s * 2));
}
execFileSync('iconutil', ['-c', 'icns', '-o', path.join(dir, 'icon.icns'), set]);
rmSync(tmp, {recursive: true});

// ICO: 머리 6바이트 + 그림마다 16바이트 + PNG 그대로 (256은 0으로 적는다)
const sizes = [16, 24, 32, 48, 64, 128, 256];
const images = [];
for (const s of sizes) images.push(await png(960, s));
const head = Buffer.alloc(6 + 16 * sizes.length);
head.writeUInt16LE(1, 2);
head.writeUInt16LE(sizes.length, 4);
let offset = head.length;
sizes.forEach((s, i) => {
  const o = 6 + 16 * i;
  head.writeUInt8(s % 256, o);
  head.writeUInt8(s % 256, o + 1);
  head.writeUInt16LE(1, o + 4);
  head.writeUInt16LE(32, o + 6);
  head.writeUInt32LE(images[i].length, o + 8);
  head.writeUInt32LE(offset, o + 12);
  offset += images[i].length;
});
writeFileSync(path.join(dir, 'icon.ico'), Buffer.concat([head, ...images]));
writeFileSync(path.join(dir, 'icon.png'), await png(960, 512));
await browser.close();
