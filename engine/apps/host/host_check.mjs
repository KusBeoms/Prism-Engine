// prism_editor_host 검사 (ctest가 부른다). Electron main처럼 한 줄 JSON으로 묻고 답을 본다.
//   node host_check.mjs <prism_editor_host> --no-gpu          명령·목록·되돌리기·변경 묶음
//   node host_check.mjs <prism_editor_host> --fifo            같은 검사를 에디터처럼 이름 있는 관(FIFO)으로 (윈도는 없음)
//   node host_check.mjs <prism_editor_host> --frame <파일>     그림 한 장 (Vulkan 장치가 없으면 2로 끝 = 건너뜀)
import {execFileSync, spawn} from 'node:child_process';
import {createReadStream, createWriteStream, mkdtempSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {createInterface} from 'node:readline';

const [exe, mode, file] = process.argv.slice(2);
const args = mode === '--frame' ? ['--frames', file] : ['--no-gpu'];
let dir = '';
if (mode === '--fifo') {
  dir = mkdtempSync(join(tmpdir(), 'prism-host-check-'));
  execFileSync('mkfifo', [join(dir, 'in'), join(dir, 'out')]);
  args.push('--in', join(dir, 'in'), '--out', join(dir, 'out'));
  process.on('exit', () => rmSync(dir, {recursive: true, force: true}));
}
const child = spawn(exe, args, {stdio: ['pipe', 'pipe', 'inherit']});
const send = dir ? createWriteStream(join(dir, 'in')) : child.stdin;
const lines = createInterface({input: dir ? createReadStream(join(dir, 'out')) : child.stdout});
const waiting = [];
lines.on('line', (l) => waiting.shift()?.(JSON.parse(l)));
let next = 1;
const ask = (req) => new Promise((resolve) => {
  waiting.push(resolve);
  send.write(JSON.stringify({id: next++, ...req}) + '\n');
});
const fail = (why) => {
  console.error(`실패: ${why}`);
  child.kill();
  process.exit(1);
};
const timer = setTimeout(() => fail('시간 초과'), mode === '--fifo' ? 60000 : 240000);

try {
  if (mode !== '--frame') {
    const list = (await ask({list: true})).reply;
    const names = new Set(list.map((c) => c.name));
    for (const n of ['scene.create', 'edit.undo', 'ui.screen.list', 'viewer.camera.reset']) if (!names.has(n)) fail(`목록에 ${n}이 없음`);
    const first = (await ask({changes: true})).reply;
    if (!first) fail('처음 변경 묶음이 비었음');
    const made = (await ask({call: 'scene.create', args: {shape: 'box', name: '호스트 상자'}, origin: 'mcp'})).reply;
    if (!made.ok) fail(`scene.create: ${made.error}`);
    const after = (await ask({changes: true})).reply;
    if (!after || after.history.size < 1) fail('만든 뒤 변경 묶음에 기록이 없음');
    if ((await ask({changes: true})).reply !== null) fail('바뀐 것이 없는데 묶음이 옴');
    const undo = (await ask({call: 'edit.undo'})).reply;
    if (!undo.ok) fail(`edit.undo: ${undo.error}`);
    const frame = (await ask({frame: {width: 64, height: 64}})).reply;
    if (frame.ok) fail('장치 없이 프레임이 그려졌다고 함');
    console.log(`명령 ${list.length}개, 만들기·되돌리기·변경 묶음 통과`);
  } else {
    const r = (await ask({frame: {width: 320, height: 180, ratio: 1}, input: [{t: 'move', x: 160, y: 90}]})).reply;
    if (!r.ok) {
      if (/장치/.test(r.error)) {
        console.log(`건너뜀: ${r.error}`);
        child.kill();
        process.exit(2);
      }
      fail(r.error);
    }
    // 두 번째 프레임까지 그려 본다 (첫 프레임은 셰이더를 준비한다)
    const r2 = (await ask({frame: {width: 320, height: 180, ratio: 1}})).reply;
    if (!r2.ok || r2.seq !== 2) fail(`두 번째 프레임: ${JSON.stringify(r2)}`);
    const b = readFileSync(file);
    if (b.toString('latin1', 0, 4) !== 'PRFM') fail('그림 파일 머리가 아님');
    const w = b.readUInt32LE(8), h = b.readUInt32LE(12);
    if (w !== 320 || h !== 180 || b.length !== 16 + w * h * 4) fail(`크기가 맞지 않음 ${w}×${h}, ${b.length}바이트`);
    let lit = 0;
    for (let i = 16; i < b.length; i += 4) if (b[i] + b[i + 1] + b[i + 2] > 30) ++lit;
    if (lit < (w * h) / 4) fail(`그림이 거의 비었음 (${lit}화소)`);
    console.log(`그림 ${w}×${h}, 밝은 화소 ${lit}개`);
  }
  await ask({quit: true});
  clearTimeout(timer);
  process.exit(0);
} catch (e) {
  fail(e.message);
}
