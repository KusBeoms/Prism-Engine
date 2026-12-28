// prism_editor_host 검사 (ctest가 부른다). Electron main처럼 한 줄 JSON으로 묻고 답을 본다.
//   node host_check.mjs <prism_editor_host> --no-gpu          명령·목록·되돌리기·변경 묶음
//   node host_check.mjs <prism_editor_host> --pipes           같은 검사를 에디터처럼 관 셋으로. 그 뒤 강제로 끝내고 적어 둔 작업을 되살린다
//   node host_check.mjs <prism_editor_host> --frame <파일>     그림 한 장 (그래픽 장치가 없으면 2로 끝 = 건너뜀)
import {execFileSync, spawn} from 'node:child_process';
import {createReadStream, createWriteStream, existsSync, mkdirSync, mkdtempSync, openSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {createInterface} from 'node:readline';

const [exe, mode, file] = process.argv.slice(2);
const args = mode === '--frame' ? ['--frames', file] : ['--no-gpu'];
let dir = '';
const windows = process.platform === 'win32';
const home = mkdtempSync(join(tmpdir(), 'prism-host-home-'));  // 쓰는 사람의 자료 폴더를 건드리지 않는다
const env = {...process.env, PRISM_HOME: home};
if (mode === '--pipes') {
  dir = mkdtempSync(join(tmpdir(), 'prism-host-check-'));
  const base = windows ? `\\\\.\\pipe\\prism-check-${process.pid}-` : `${dir}/`;
  if (!windows) execFileSync('mkfifo', ['in', 'out', 'done'].map((n) => base + n));
  args.push('--in', `${base}in`, '--out', `${base}out`, '--frame-out', `${base}done`, '--journal', join(dir, 'work.json'));
}
process.on('exit', () => {for (const d of [dir, home]) if (d) try {rmSync(d, {recursive: true, force: true});} catch {/* 윈도우: 아직 쥐고 있다 */}});
const child = spawn(exe, args, {stdio: ['pipe', 'pipe', 'inherit'], env});
/** 관을 연다. 윈도우는 호스트가 만들 때까지 다시 해 본다 */
const channel = async (name) => {
  const p = args[args.indexOf(name) + 1];
  for (let i = 0; windows; ++i) {
    try {return openSync(p, 'r+');} catch (e) {if (i > 600) throw e;}
    await new Promise((r) => setTimeout(r, 50));
  }
  return null;
};
const opened = {};
if (dir) for (const n of ['--in', '--out', '--frame-out']) opened[n] = {path: args[args.indexOf(n) + 1], fd: await channel(n) ?? undefined};
const from = (n) => createReadStream(opened[n].path, {fd: opened[n].fd});
const send = dir ? createWriteStream(opened['--in'].path, {fd: opened['--in'].fd}) : child.stdin;
const waiting = [], waitingFrames = [];
createInterface({input: dir ? from('--out') : child.stdout}).on('line', (l) => waiting.shift()?.(JSON.parse(l)));
if (dir) createInterface({input: from('--frame-out')}).on('line', (l) => waitingFrames.shift()?.(JSON.parse(l)));
let next = 1;
const ask = (req) => new Promise((resolve) => {
  (dir && req.frame ? waitingFrames : waiting).push(resolve);
  send.write(JSON.stringify({id: next++, ...req}) + '\n');
});
const fail = (why) => {
  console.error(`실패: ${why}`);
  child.kill();
  process.exit(1);
};
const timer = setTimeout(() => fail('시간 초과'), mode === '--pipes' ? 60000 : 240000);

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
    // 저장한 뒤에 에디터가 .ts에서 만든 .js를 넣어도 고친 것으로 보지 않는다. 사람이 고친 파일은 본다
    const saveDir = mkdtempSync(join(tmpdir(), 'prism-host-save-'));
    process.on('exit', () => rmSync(saveDir, {recursive: true, force: true}));
    const must = async (call, args = {}) => {
      const r = (await ask({call, args})).reply;
      if (!r.ok) fail(`${call}: ${r.error}`);
      return r.result;
    };
    const dirty = async () => (await must('file.status')).scenes.some((s) => s.dirty);
    await must('scene.create', {shape: 'box'});
    await must('ui.screen.add', {name: 'hud'});
    await must('ui.file.set', {name: 'hud', path: 'extra.ts', text: 'let a: number = 1;'});
    await must('file.save.as', {path: join(saveDir, 'a.prism')});
    if (await dirty()) fail('저장했는데 고친 것으로 보임');
    await must('ui.file.compiled', {name: 'hud', path: 'extra.js', text: 'let a = 1;'});
    if (await dirty()) fail('저절로 만든 .js를 고친 것으로 봄');
    await must('ui.file.set', {name: 'hud', path: 'extra.ts', text: 'let a: number = 2;'});
    if (!await dirty()) fail('고친 .ts를 보지 못함');
    if (mode === '--pipes') {
      // 저장하지 않은 작업을 둔 채 강제로 끝내고, 적어 둔 것으로 프로젝트 파일을 만든다
      const journal = join(dir, 'work.json'), out = join(dir, 'rescued.prism');
      await ask({call: 'scene.create', args: {shape: 'box', name: '살린 상자'}});
      await must('script.add', {path: 'player.ts', template: 'first-person'});
      await must('game.settings.set', {name: '살린 게임'});
      const roots = async () => [(await must('ui.root.get')).path, (await must('script.root.get')).path], before = await roots();
      await must('file.save.copy', {path: join(saveDir, 'copy.prism')});
      if ((await roots()).join() !== before.join()) fail('사본을 저장한 뒤 2D 화면·스크립트 폴더가 바뀜');
      await ask({call: 'ui.screen.add', args: {name: 'score'}});
      for (let i = 0; !(existsSync(journal) && /살린 상자[^]*score/.test(readFileSync(journal, 'utf8'))); ++i) {
        if (i > 200) fail('작업을 적어 두지 않음');
        await ask({frame: {width: 64, height: 64}});
        await new Promise((r) => setTimeout(r, 50));
      }
      // 고친 바로 다음 그림에서 죽어도 남는다: 그림을 한 장도 청하지 않고 끝낸다 (드라이버는 흔히 새로 고친 것을 그리다 죽는다)
      await new Promise((r) => setTimeout(r, 400));
      await must('scene.create', {shape: 'box', name: '그리기 전 상자'});
      for (let i = 0; !readFileSync(journal, 'utf8').includes('그리기 전 상자'); ++i) {
        if (i > 40) fail('그림이 끝나기 전에는 고친 것을 적어 두지 않음');
        await new Promise((r) => setTimeout(r, 50));
      }
      // 한 번 못 적어도(윈도우에서 백신이 파일을 쥐고 있을 때처럼) 더 고치거나 그리지 않아도 다시 적는다. 그 자리를 폴더로 막아 흉내 낸다
      rmSync(journal);
      mkdirSync(join(journal, 'x'), {recursive: true});
      await must('scene.create', {shape: 'box', name: '막힌 동안 상자'});
      for (let i = 0; !(existsSync(`${journal}.tmp`) && readFileSync(`${journal}.tmp`, 'utf8').includes('막힌 동안 상자')); ++i) {
        if (i > 60) fail('막힌 동안 적어 보지 않음');
        await new Promise((r) => setTimeout(r, 50));
      }
      await new Promise((r) => setTimeout(r, 300));
      rmSync(journal, {recursive: true});
      for (let i = 0; !(existsSync(journal) && readFileSync(journal, 'utf8').includes('막힌 동안 상자')); ++i) {
        if (i > 60) fail('한 번 못 적은 뒤 다시 적지 않음');
        await new Promise((r) => setTimeout(r, 50));
      }
      const gone = new Promise((r) => child.once('exit', r));
      child.kill('SIGKILL');
      await gone;
      execFileSync(exe, ['--no-gpu', '--rescue', journal, out], {stdio: ['ignore', 'ignore', 'inherit'], env});
      if (readFileSync(out).toString('latin1', 0, 2) !== 'PK') fail('살린 파일이 프로젝트가 아님');
      const again = spawn(exe, ['--no-gpu'], {stdio: ['pipe', 'pipe', 'inherit'], env});
      const answers = createInterface({input: again.stdout})[Symbol.asyncIterator]();
      const reply = async (call, args = {}) => {
        again.stdin.write(JSON.stringify({id: 1, call, args}) + '\n');
        return JSON.parse((await answers.next()).value).reply;
      };
      const open = await reply('file.open', {path: out, unsaved: true});
      if (!open.ok || open.result.nodes < 1) fail(`살린 파일을 열지 못함: ${JSON.stringify(open)}`);
      const screens = await reply('ui.get'), files = await reply('file.status');
      if (screens.result?.screens?.length !== 2) fail('2D 화면이 돌아오지 않음');
      if (!(await reply('script.get')).result?.files?.['player.ts']) fail('스크립트가 돌아오지 않음');
      if ((await reply('game.settings.get')).result?.name !== '살린 게임') fail('게임 설정이 돌아오지 않음');
      if (!files.result.scenes.some((s) => s.dirty)) fail('되살린 씬이 저장된 것으로 보임');
      again.kill();
      console.log(`강제로 끝낸 뒤 되살림: 노드 ${open.result.nodes}개`);
      process.exit(0);
    }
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
    const b = readFileSync(`${file}.0`);  // 차례 2
    if (b.toString('latin1', 0, 4) !== 'PRFM') fail('그림 파일 머리가 아님');
    const w = b.readUInt32LE(8), h = b.readUInt32LE(12);
    if (w !== 320 || h !== 180 || b.length !== 16 + w * h * 4) fail(`크기가 맞지 않음 ${w}×${h}, ${b.length}바이트`);
    let lit = 0;
    for (let i = 16; i < b.length; i += 4) if (b[i] + b[i + 1] + b[i + 2] > 30) ++lit;
    if (lit < (w * h) / 4) fail(`그림이 거의 비었음 (${lit}화소)`);
    console.log(`그림 ${w}×${h}, 밝은 화소 ${lit}개`);
    // 게임을 켰다 멈추기: 스크립트가 폴더 안에서 노드를 복사하고 없앤 뒤 멈추고, 에디터처럼 바로 노드 나무를 읽는다
    const must = async (call, args = {}) => {
      const a = (await ask({call, args})).reply;
      if (!a.ok) fail(`${call}: ${a.error}`);
      return a.result;
    };
    const parent = (await must('scene.create', {shape: 'empty', name: 'Team'})).id;
    for (const name of ['Player', 'Ball']) await must('scene.create', {shape: 'box', name, parent});
    await must('script.file.set', {path: 'team.ts', text: "export default class extends Script { start() { for (let i = 0; i < 5; ++i) scene.find('Player').clone([i, 0, 3]); scene.find('Ball').destroy(); } }"});
    await must('scene.create', {shape: 'empty', name: 'Main', components: {script: {file: 'team.ts'}}});
    const team = async () => (await must('scene.tree', {depth: 64, flags: true})).nodes.find((n) => n.id === parent).children.map((n) => n.name).join();
    for (let i = 0; i < 3; ++i) {
      await must('play.start', {mode: 'game'});
      for (let n = 0; n < 3; ++n) await ask({frame: {width: 320, height: 180, ratio: 1, dt: 1 / 30}});
      if (await team() !== 'Player,Player,Player,Player,Player,Player') fail(`플레이 중 노드 나무: ${await team()}`);
      await must('play.stop');
      if (await team() !== 'Player,Ball') fail(`멈춘 뒤 노드 나무: ${await team()}`);
    }
    console.log('플레이 켜고 멈추기 세 번');
    // 최대 FPS 재기: 에디터는 그림을 드문드문 청하고, 엔진은 그 사이를 스스로 채운다. 게임 시계는 진짜 시간대로 간다
    const wait = (ms) => new Promise((r) => setTimeout(r, ms));
    const drive = async (seconds) => {
      const t0 = performance.now();
      let asked = 0;
      while (performance.now() - t0 < seconds * 1000) {
        const f = (await ask({frame: {width: 32, height: 18, ratio: 1, dt: 0.25}})).reply;  // dt는 일부러 틀리게: 제한을 푼 동안은 쓰지 않는다
        if (!f.ok) fail(`제한을 푼 채 그리기: ${f.error}`);
        ++asked;
        await wait(150);
      }
      return asked / ((performance.now() - t0) / 1000);
    };
    await must('perf.uncap', {on: true});
    await drive(0.5);
    await must('play.start', {mode: 'game'});
    const from = performance.now(), before = (await must('play.state')).frames;
    const asked = await drive(3), rate = await must('perf.rate');
    const steps = (await must('play.state')).frames - before, real = (performance.now() - from) / 1000 * 60;
    if (!rate.uncapped || !(rate.fps > 0)) fail(`제한을 풀고 잰 값이 없음: ${JSON.stringify(rate)}`);
    // 소프트웨어로 그리면 청한 만큼도 못 그릴 수 있다. 한 프레임이 청하는 사이보다 짧을 때만 더 그렸는지 본다
    if (rate.frame_ms < 60 && rate.fps < asked * 1.5) fail(`청한 것(초당 ${asked.toFixed(1)})보다 더 그리지 않음: ${rate.fps}`);
    if (rate.frame_ms < 200 && Math.abs(steps - real) > real * 0.25) fail(`게임 시계가 어긋남: ${steps}걸음, 진짜 시간으로는 ${real.toFixed(0)}걸음`);
    await must('play.stop');
    // 에디터가 더 청하지 않으면 쉰다
    await wait(1200);
    const idle = (await must('viewer.stats')).frames;
    await wait(400);
    if ((await must('viewer.stats')).frames !== idle) fail('3D 뷰를 보지 않는데 계속 그림');
    await must('perf.uncap', {on: false});
    console.log(`제한을 풀고 초당 ${rate.fps}프레임 (청한 것 ${asked.toFixed(1)}), 게임 ${steps}걸음 / 진짜 ${real.toFixed(0)}걸음`);
    if (!windows) {
      // 에디터처럼 그림을 소켓(fd 3)으로: 읽지 않고 두어도 명령에 답하고(서로 물리지 않음), 픽셀이 차례대로 다 온다
      const box = mkdtempSync(join(tmpdir(), 'prism-host-fd-'));
      const doneAt = join(box, 'done');
      execFileSync('mkfifo', [doneAt]);
      const other = spawn(exe, ['--need-gpu', '--frames', 'fd:3', '--frame-out', doneAt], {stdio: ['pipe', 'pipe', 'inherit', 'pipe'], env});
      const done = createInterface({input: createReadStream(doneAt)})[Symbol.asyncIterator](), out = createInterface({input: other.stdout})[Symbol.asyncIterator]();
      const fw = 1280, fh = 720, size = 16 + fw * fh * 4;
      for (const id of [1, 2]) other.stdin.write(JSON.stringify({id, frame: {width: fw, height: fh, ratio: 1}, input: []}) + '\n');
      const first = JSON.parse((await done.next()).value);
      for (let id = 3; id < 23; ++id) {
        other.stdin.write(JSON.stringify({id, call: 'scene.list', args: {}}) + '\n');
        if (JSON.parse((await out.next()).value).id !== id) fail('그림을 읽지 않는 동안 명령 답의 차례가 틀림');
      }
      const pixels = [];
      let got = 0;
      await new Promise((r) => other.stdio[3].on('data', (d) => {pixels.push(d); if ((got += d.length) >= size * 2) r();}));
      const second = JSON.parse((await done.next()).value), all = Buffer.concat(pixels);
      for (const [i, m] of [first, second].entries())
        if (!m.reply.ok || m.id !== i + 1 || all.toString('latin1', i * size, i * size + 4) !== 'PRFM' || all.readUInt32LE(i * size + 4) !== i + 1) fail(`소켓 그림 ${i + 1}: ${JSON.stringify(m)}`);
      if (all.length !== size * 2) fail('소켓으로 온 양이 맞지 않음');
      // 에디터가 그림을 읽다 말고 사라져도 스스로 끝난다
      other.stdin.write(JSON.stringify({id: 30, frame: {width: fw, height: fh, ratio: 1}, input: []}) + '\n');
      other.stdio[3].pause();
      other.stdin.end();
      const gone = await Promise.race([new Promise((r) => other.once('exit', () => r(true))), new Promise((r) => setTimeout(() => r(false), 15000))]);
      if (!gone) {other.kill('SIGKILL'); fail('에디터가 사라졌는데 끝나지 않음');}
      rmSync(box, {recursive: true, force: true});
      console.log('소켓으로 그림 두 장, 그동안 명령 20개');
    }
  }
  await ask({quit: true});
  clearTimeout(timer);
  process.exit(0);
} catch (e) {
  fail(e.message);
}
