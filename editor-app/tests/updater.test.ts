// 자동 업데이트: 새 판 고르기, 받은 파일 확인, 바꿔 끼우기와 되돌리기. 진짜 설치 파일로 하는 검사는 e2e/update.mjs
import {createHash} from 'node:crypto';
import {existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {describe, expect, it, vi} from 'vitest';
import {download, findTarget, isNewer, pickUpdate, sideNames, swap, Updater, type Release} from '../src/main/updater.js';
import {updateText} from '../src/features/updates/updates.js';

const bytes = Buffer.from('새 앱');
const sha = createHash('sha256').update(bytes).digest('hex');
const base = 'https://github.com/KusBeoms/Prism-Engine/releases/download/';
const rel = (v: string, more: object = {}, asset: object = {}): Release => ({tag_name: `v${v}`, ...more,
  assets: [{name: `PrismEngine_v${v}_linux-x64.AppImage`, size: bytes.length, digest: `sha256:${sha}`, browser_download_url: `${base}v${v}/PrismEngine_v${v}_linux-x64.AppImage`, ...asset}]});
const END = '_linux-x64.AppImage';
const tmp = () => mkdtempSync(path.join(tmpdir(), 'prism-upd-'));

describe('새 판 고르기', () => {
  it('숫자로 견준다', () => {
    expect(isNewer('v0.10.0', '0.9.9')).toBe(true);
    expect(isNewer('0.1.1', '0.1.1')).toBe(false);
    expect(isNewer('0.1.0', '0.1.1')).toBe(false);
    expect(isNewer('nightly', '0.1.1')).toBe(false);
  });
  it('가장 새것을 고르고, 초안·다른 운영체제·해시나 주소가 이상한 것은 뺀다', () => {
    expect(pickUpdate([rel('0.2.0'), rel('0.3.0'), rel('0.1.0')], '0.1.1', END)?.version).toBe('0.3.0');
    expect(pickUpdate([rel('0.2.0', {draft: true})], '0.1.1', END)).toBeNull();
    expect(pickUpdate([rel('0.2.0')], '0.1.1', '_win-x64.exe')).toBeNull();
    expect(pickUpdate([rel('0.2.0', {}, {digest: null})], '0.1.1', END)).toBeNull();
    expect(pickUpdate([rel('0.2.0', {}, {browser_download_url: 'https://example.com/a'})], '0.1.1', END)).toBeNull();
    expect(pickUpdate([rel('0.2.0', {}, {name: `../x${END}`})], '0.1.1', END)).toBeNull();
  });
  it('바꿔 끼울 수 없는 자리는 까닭을 말한다', () => {
    expect(findTarget('/private/var/x/AppTranslocation/1/d/P.app/Contents/MacOS/P', {}, 'darwin')).toContain('Applications');
    expect(findTarget('/usr/bin/electron', {}, 'linux')).toContain('직접');
    expect(findTarget('C:\\p.exe', {}, 'win32', 'x64')).toMatchObject({kind: 'win', file: '_win-x64.exe'});
  });
});

describe('받기와 바꾸기', () => {
  const up = pickUpdate([rel('0.2.0')], '0.1.1', END)!;
  it('해시나 크기가 다르면 지우고 실패한다', async () => {
    const dir = tmp();
    const file = await download(up, dir, async () => new Response(bytes), () => {});
    expect(readFileSync(file)).toEqual(bytes);
    const bad = tmp();
    await expect(download(up, bad, async () => new Response(Buffer.from('나쁜 앱')), () => {})).rejects.toThrow('다릅니다');
    await expect(download(up, bad, async () => new Response('', {status: 404}), () => {})).rejects.toThrow('404');
    expect(readdirSync(bad)).toEqual([]);
  });
  it('새 앱이 없으면 옛 앱이 그대로 남는다', () => {
    const target = path.join(tmp(), 'app');
    writeFileSync(target, '옛');
    expect(() => swap(target)).toThrow();
    expect(readFileSync(target, 'utf8')).toBe('옛');
  });

  const make = (more = {}) => {
    const dir = tmp(), target = path.join(dir, 'Prism.AppImage');
    writeFileSync(target, '옛');
    const relaunch = vi.fn(), quit = vi.fn();
    const u = new Updater({version: '0.1.1', target: {kind: 'appimage', file: END, target}, dir: path.join(dir, 'updates'), auto: true,
      get: async (url: string) => url.startsWith('https://api.') ? Response.json([rel('0.2.0')]) : new Response(bytes), relaunch, quit, changed: () => {}, ...more});
    return {u, target, relaunch, quit};
  };
  it('받아 두고, 다시 시작을 누르면 바꿔 끼우고 다시 켠다', async () => {
    const {u, target, relaunch, quit} = make();
    await u.check();
    expect(u.state).toMatchObject({phase: 'ready', version: '0.2.0'});
    expect(readFileSync(target, 'utf8')).toBe('옛');  // 아직 그대로
    await u.apply();
    expect(quit).toHaveBeenCalled();
    u.onQuit();
    expect(readFileSync(target)).toEqual(bytes);
    expect(relaunch).toHaveBeenCalledWith(target);
  });
  it('그냥 끄면 바꿔 끼우기만 하고 다시 켜지 않는다', async () => {
    const {u, target, relaunch} = make();
    await u.check();
    u.onQuit();
    expect(readFileSync(target)).toEqual(bytes);
    expect(relaunch).not.toHaveBeenCalled();
  });
  it('인터넷이 안 되면 저절로 볼 때는 조용히, 누른 것이면 알린다', async () => {
    const log = vi.spyOn(console, 'error').mockImplementation(() => {});
    const {u, target} = make({get: async () => {throw new Error('끊김');}});
    await u.check(true);
    expect(u.state.phase).toBe('idle');
    await u.check();
    expect(u.state).toMatchObject({phase: 'error', message: '끊김'});
    u.onQuit();
    expect(readFileSync(target, 'utf8')).toBe('옛');
    log.mockRestore();
  });
  it('바꿀 수 없는 설치면 새 판이 있다고만 알린다', async () => {
    const {u} = make({target: '권한 없음'});
    await u.check();
    expect(u.state).toMatchObject({phase: 'manual', version: '0.2.0', message: '권한 없음'});
    expect(updateText(u.state)).toContain('0.2.0');
  });
  it('켤 때 지난번에 남은 옛 앱을 치운다', () => {
    const dir = tmp(), target = path.join(dir, 'P.app');
    mkdirSync(sideNames(target).old);
    make({target: {kind: 'mac', file: 'x', target}});
    expect(existsSync(sideNames(target).old)).toBe(false);
  });
});
