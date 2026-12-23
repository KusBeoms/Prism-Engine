// @vitest-environment node
import {mkdtempSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {expect, it} from 'vitest';
import {saveJson} from '../src/main/atomic-json.js';

it('겹쳐 저장해도 언제 읽든 온전한 JSON이고, 마지막 것이 남는다', async () => {
  const dir = mkdtempSync(path.join(tmpdir(), 'prism-json-'));
  const file = path.join(dir, 'a', 'layout.json');
  await saveJson(file, {n: -1});
  let running = true;
  const all = Promise.all(Array.from({length: 40}, (_, n) => saveJson(file, {n, pad: 'x'.repeat((40 - n) * 20000)}))).then(() => {running = false;});
  while (running) {
    expect(typeof JSON.parse(readFileSync(file, 'utf8')).n).toBe('number');
    await new Promise((r) => setImmediate(r));
  }
  await all;
  expect(JSON.parse(readFileSync(file, 'utf8')).n).toBe(39);
  rmSync(dir, {recursive: true});
});
