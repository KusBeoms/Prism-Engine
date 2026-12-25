// 상태 줄의 엔진 표시: 엔진, GPU 방식, 광선을 하드웨어로 좇는지. 호스트에 주는 환경(함께 넣은 naga)
import {expect, it} from 'vitest';
import {mkdtempSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import type {Engine} from '../src/app/engine.js';
import {engineLabel} from '../src/app/shell.js';
import {hostEnv} from '../src/main/host.js';

const fake = (kind: string, stats: object, rt: object) =>
  ({kind, tryCall: (n: string) => ({ok: true, result: n === 'viewer.stats' ? stats : {rt}})}) as unknown as Engine;

it('엔진·GPU·광선 방식을 보인다', () => {
  expect(engineLabel(fake('native', {backend: 'metal', adapter: 'M4', hardware_rays: true}, {})).text).toBe('네이티브 · Metal · 하드웨어 광선');
  expect(engineLabel(fake('native', {backend: 'metal', adapter: 'M4', hardware_rays: true}, {})).title).toContain('그래픽 장치: M4');
  expect(engineLabel(fake('wasm', {backend: 'webgpu'}, {active: true})).text).toBe('웹 · WebGPU · 소프트웨어 광선');
  // 장치는 할 수 있어도 지금 소프트웨어로 그리고 있으면 그렇게 보인다
  expect(engineLabel(fake('native', {backend: 'vulkan', hardware_rays: true}, {path_trace: true, hardware: false})).text).toBe('네이티브 · Vulkan · 소프트웨어 광선');
});

it('함께 넣은 naga를 알리고, 사람이 정한 것이 앞선다', () => {
  const dir = mkdtempSync(path.join(tmpdir(), 'prism-env-')), naga = path.join(dir, process.platform === 'win32' ? 'naga.exe' : 'naga');
  expect(hostEnv(path.join(dir, 'host'), {}).PRISM_NAGA).toBeUndefined();
  writeFileSync(naga, '');
  expect(hostEnv(path.join(dir, 'host'), {}).PRISM_NAGA).toBe(naga);
  expect(hostEnv(path.join(dir, 'host'), {PRISM_NAGA: '/내/naga'}).PRISM_NAGA).toBe('/내/naga');
  expect(hostEnv(path.join(dir, 'host'), {PRISM_EDITOR_HIDDEN: '1'}).SDL_AUDIO_DRIVER).toBe('dummy');
});
