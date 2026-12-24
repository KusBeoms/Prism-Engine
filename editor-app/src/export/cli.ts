// 명령줄 내보내기: node tools/export-game.mjs 게임.prism --out 폴더 [--target mac-arm64,web] [--players 폴더] [--engine 폴더]
import * as path from 'node:path';
import {exportGame, targetProblem, TARGETS, type Kit, type Target} from './game.js';

const HELP = `프로젝트(.prism)를 에디터 없이 켜지는 게임으로 내보낸다.
  node tools/export-game.mjs <게임.prism> --out <폴더> [--target ${TARGETS.join(',')}]
    --target   쉼표로 여러 개. 비우면 지금 만들 수 있는 것 모두
    --players  플레이어 폴더 (기본 editor-app/players, node tools/build-player.mjs로 만든다)
    --engine   웹 엔진 폴더 (기본 build/web/engine/apps/viewer)
이름·아이콘·첫 씬은 프로젝트에 저장된 게임 설정(game.settings.set)을 쓴다. 이미 있는 파일은 덮어쓰지 않는다.`;

async function main(argv: string[]): Promise<void> {
  const root = path.resolve(__dirname, '..', '..');
  const opts: Record<string, string> = {}, files: string[] = [];
  for (let i = 0; i < argv.length; ++i) {
    if (argv[i] === '--help' || argv[i] === '-h') return console.log(HELP);
    if (!argv[i].startsWith('--')) files.push(argv[i]);
    else if (['--out', '--target', '--players', '--engine'].includes(argv[i]) && argv[i + 1]) opts[argv[i].slice(2)] = argv[++i];
    else throw new Error(`모르는 인자: ${argv[i]}\n${HELP}`);
  }
  if (files.length !== 1 || !opts.out) throw new Error(HELP);
  const kit: Kit = {
    players: path.resolve(opts.players ?? path.join(root, 'players')), page: path.join(root, 'dist/player'), licenses: path.join(root, 'dist/player/licenses'),
    engine: path.resolve(opts.engine ?? process.env.PRISM_ENGINE_DIR ?? path.join(root, '../build/web/engine/apps/viewer')), icon: path.join(root, 'icons/icon.png'),
  };
  let targets = (opts.target?.split(',') ?? []) as Target[];
  for (const t of targets) if (!TARGETS.includes(t)) throw new Error(`모르는 대상: ${t} (${TARGETS.join(', ')})`);
  if (!targets.length)
    for (const t of TARGETS) {
      const why = await targetProblem(t, kit);
      if (why) console.log(`건너뜀 ${t}: ${why}`);
      else targets = [...targets, t];
    }
  const stop = new AbortController();
  process.once('SIGINT', () => stop.abort(new Error('그만둠')));
  const r = await exportGame({project: path.resolve(files[0]), out: path.resolve(opts.out), targets, kit, signal: stop.signal,
    identity: process.env.PRISM_CODESIGN_IDENTITY, step: (t) => console.log(t)});
  for (const f of r.files) console.log(`${f.path}  ${(f.size / 1e6).toFixed(1)}MB`);
  for (const n of r.notes) console.log(`알림: ${n}`);
}

main(process.argv.slice(2)).catch((e: Error) => {
  console.error(e.message);
  process.exitCode = 1;
});
