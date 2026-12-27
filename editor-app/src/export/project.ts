// 내보낼 프로젝트(.prism) 살펴보기: 게임 설정, 첫 씬, 빠진 에셋, 이 컴퓨터의 폴더 이름이 남았는지.
import {homedir} from 'node:os';
import * as path from 'node:path';
import {openZip, type Zip} from '../player/zip.js';
import {fileSource} from './archive.js';

export interface GameSettings {
  name: string; id: string; version: string; scene: string;
  width: number; height: number; fullscreen: boolean;
  /** 온라인 게임이 닿는 서버 (길을 뺀 wss://이름:포트). 없으면 온라인을 쓰지 않는다 */
  server?: string;
}
export interface ProjectInfo {
  settings: GameSettings;
  icon: Uint8Array | null;
  /** 씬이 쓰지만 파일에 없는 것 (그래도 내보낼 수 있다) */
  missing: string[];
  /** 내보낼 수 없는 까닭 */
  problems: string[];
}

const text = new TextDecoder();
const FILE_KEYS = new Set(['clip', 'sky_image', 'base_map', 'normal_map', 'scrape_clip', 'roll_clip']);  // project_file.cpp의 kFileKeys와 같다
const MEDIA = /\.(png|jpe?g|webp|tga|bmp|hdr|exr|ktx2|dds|wav)$/i;
const ID = /^[0-9a-f]{32}$/;

type Json = null | boolean | number | string | Json[] | {[k: string]: Json};
interface Refs {files: Set<string>; assets: Map<string, string>}

function findRefs(j: Json, r: Refs): void {
  if (Array.isArray(j)) return j.forEach((x) => findRefs(x, r));
  if (!j || typeof j !== 'object') return;
  for (const [k, v] of Object.entries(j)) {
    if (typeof v === 'string') {
      if (FILE_KEYS.has(k) && MEDIA.test(v)) r.files.add(v);
      if (k === 'asset' && ID.test(v)) r.assets.set(v, '메시');
      if (k === 'material' && ID.test(v)) r.assets.set(v, '재질');
    } else {
      if (Array.isArray(v) && (k === 'impact_clips' || k === 'materials'))
        for (const x of v)
          if (typeof x === 'string') {
            if (k === 'materials' && ID.test(x)) r.assets.set(x, '재질');
            if (k === 'impact_clips' && MEDIA.test(x)) r.files.add(x);
          }
      if (k === 'prefab' && v && typeof v === 'object' && !Array.isArray(v) && typeof v.id === 'string' && ID.test(v.id)) r.assets.set(v.id, '프리팹');
      findRefs(v, r);
    }
  }
}

/** .pmesh 머리의 JSON (메시 자료는 읽지 않아도 되지만 ZIP 안이라 통째로 푼다) */
function meshHead(b: Uint8Array): Json {
  if (b.length < 12 || text.decode(b.subarray(0, 4)) !== 'PMSH') return null;
  const n = new DataView(b.buffer, b.byteOffset).getUint32(8, true);
  return JSON.parse(text.decode(b.subarray(12, 12 + n))) as Json;
}

/** 앱 이름으로 쓸 수 있게 */
export const cleanName = (s: string) => s.normalize('NFC').replace(/[\u0000-\u001f\u007f/\\:*?"<>|]/g, '_').replace(/^[-. ]+|[. ]+$/g, '') || 'game';

export async function readProject(file: string, home = homedir()): Promise<ProjectInfo> {
  const src = await fileSource(file);
  try {
    const zip = await openZip(src);
    return await inspect(zip, path.basename(file).replace(/\.prism$/i, ''), home);
  } finally {
    await src.close();
  }
}

async function inspect(zip: Zip, base: string, home: string): Promise<ProjectInfo> {
  const head = await zip.read('project.json');
  const pj = head && JSON.parse(text.decode(head)) as {format?: string; id?: string; start?: string; scenes?: {name: string; file: string}[]; game?: Partial<GameSettings> & {icon?: string}};
  if (!pj || pj.format !== 'prism.project' || !pj.scenes?.length) throw new Error('프리즘 프로젝트(.prism)가 아님');
  const g = pj.game ?? {};
  const settings: GameSettings = {
    name: cleanName(g.name || base), id: g.id || `prism.game.g${(pj.id ?? '').slice(0, 16)}`, version: g.version || '1.0.0',
    scene: g.scene || pj.start || pj.scenes[0].name, width: g.width || 1280, height: g.height || 720, fullscreen: !!g.fullscreen,
  };
  const scripts = await zip.read('scripts/scripts.json');
  const url = scripts && (JSON.parse(text.decode(scripts)) as {net?: {server?: unknown}}).net?.server;
  // 페이지의 콘텐츠 규칙에 그대로 들어가므로 모양을 다시 본다 (주소 규칙은 엔진의 net.server.set)
  const server = typeof url === 'string' ? /^wss?:\/\/(\[::1\]|[A-Za-z0-9.-]+)(:\d{1,5})?(?=\/|$)/.exec(url)?.[0] : undefined;
  if (server) settings.server = server;
  const problems: string[] = [], missing = new Set<string>(), leaks: string[] = [];
  // 값은 엔진이 저장할 때 보지만, 손으로 고친 파일도 여기로 온다: 앱 id는 폴더 이름이 되므로 다시 본다
  if (!/^[A-Za-z][A-Za-z0-9-]*(\.[A-Za-z][A-Za-z0-9-]*)+$/.test(settings.id)) problems.push(`앱 id가 맞지 않음: ${settings.id}`);
  if (!/^\d{1,5}\.\d{1,5}\.\d{1,5}$/.test(settings.version)) problems.push(`버전이 맞지 않음: ${settings.version}`);
  if (!pj.scenes.some((s) => s.name === settings.scene)) problems.push(`첫 씬이 프로젝트에 없음: ${settings.scene} (있는 씬: ${pj.scenes.map((s) => s.name).join(', ')})`);

  // 폴더 이름 뒤에 글자가 더 있으면(/root와 /rooted) 다른 폴더다
  const homes = home.length > 3 ? [home, home.replace(/\\/g, '\\\\'), home.replace(/\\/g, '/')].map((x) => new RegExp(`${x.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}(?![\\p{L}\\p{N}_-])`, 'iu')) : [];
  const refs: Refs = {files: new Set(), assets: new Map()}, have = new Set<string>();
  for (const name of zip.entries.keys()) {
    const kind = /\.(pscene|pmat|pprefab|pmesh)$/.exec(name)?.[1];
    const data = (await zip.read(name))!;
    if (MEDIA.test(name)) {  // 그림 프로그램이 원본 경로를 그림 안에 적어 두기도 한다
      if (home.length > 3 && Buffer.from(data.buffer, data.byteOffset, data.length).includes(home)) leaks.push(name);
      continue;
    }
    const j = kind === 'pmesh' ? meshHead(data) : kind ? JSON.parse(text.decode(data)) as Json : null;
    if (kind) {
      const id = (j as {id?: string} | null)?.id;
      if (name.startsWith('assets/') && id) have.add(id);
      if (kind === 'pmat') {  // 재질의 그림은 같은 폴더의 이름만 적혀 있다
        const own: Refs = {files: new Set(), assets: refs.assets};
        findRefs(j, own);
        own.files.forEach((f) => refs.files.add(f.includes('/') ? f : `assets/${f}`));
      } else findRefs(j, refs);
    }
    const body = kind === 'pmesh' ? JSON.stringify(j) : text.decode(data);
    if (homes.some((r) => r.test(body))) leaks.push(name);
  }
  for (const f of refs.files) if (!zip.entries.has(f)) missing.add(f.replace(/^assets\//, ''));
  for (const [id, kind] of refs.assets) if (!have.has(id)) missing.add(`${kind} ${id.slice(0, 8)}`);
  if (leaks.length) problems.push(`이 컴퓨터의 폴더 이름이 들어 있음: ${leaks.join(', ')}. 다른 컴퓨터에는 없는 경로이니 지운 뒤 다시 내보내세요`);
  const icon = g.icon ? await zip.read(g.icon) : null;
  if (g.icon && !icon) missing.add('아이콘');
  return {settings, icon, missing: [...missing].sort(), problems};
}
