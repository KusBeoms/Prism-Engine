// background.html을 DMG 배경 PNG(1배·2배)로 찍는다. 맥에서 돌린다(시스템 글꼴).
import {chromium} from '@playwright/test';
import * as path from 'node:path';
const dir = import.meta.dirname;
const browser = await chromium.launch({channel: 'chromium'});
for (const [scale, name] of [[1, 'background.png'], [2, 'background@2x.png']]) {
  const page = await browser.newPage({viewport: {width: 660, height: 480}, deviceScaleFactor: scale});
  await page.goto(`file://${path.join(dir, 'background.html')}`);
  await page.screenshot({path: path.join(dir, name)});
}
await browser.close();
