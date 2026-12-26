// 터미널의 셸 관리(폴더, 셸 고르기, 환경, 흐름 조절)와 도움말이 알려 주는 MCP 명령
import {existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {describe, expect, it, vi} from 'vitest';
import {AiTools} from '../src/main/ai-tools.js';
import {mcpAddCommands, mcpServerFile} from '../src/main/mcp-install.js';
import {projectFolder, shellCommand, shellEnv, Terminals, type PtyModule} from '../src/main/terminal.js';

function fake() {
  const ptys: any[] = [];
  const spawn = vi.fn((file: string, args: string[], opts: any) => {
    const p: any = {file, args, opts, write: vi.fn(), resize: vi.fn(), pause: vi.fn(), resume: vi.fn(), kill: vi.fn(),
      onData: (fn: any) => {p.data = fn;}, onExit: (fn: any) => {const before = p.exit; p.exit = (e: any) => {before?.(e); fn(e);};}};
    ptys.push(p);
    return p;
  });
  const onData = vi.fn(), onExit = vi.fn();
  const t = new Terminals({load: () => ({spawn}) as unknown as PtyModule, folder: () => '/proj', onData, onExit, env: {SHELL: '/bin/zsh', PATH: '/bin'}});
  return {t, ptys, onData, onExit};
}

describe('터미널', () => {
  it('프로젝트 파일이 있는 폴더에서 연다. 저장 전이거나 폴더가 없으면 홈', () => {
    const dir = mkdtempSync(path.join(tmpdir(), 'prism-term-'));
    expect(projectFolder(path.join(dir, 'a.prism'), '/home/me')).toBe(dir);
    rmSync(dir, {recursive: true});
    expect(projectFolder(path.join(dir, 'a.prism'), '/home/me')).toBe('/home/me');
    expect(projectFolder(null, '/home/me')).toBe('/home/me');
  });

  it('맥·리눅스는 사용자의 로그인 셸, 윈도우는 cmd', () => {
    expect(shellCommand({SHELL: '/bin/fish'}, 'linux')).toEqual({file: '/bin/fish', args: ['-l']});
    expect(shellCommand({}, 'darwin').file).toBe('/bin/zsh');
    expect(shellCommand({COMSPEC: 'C:\\W\\cmd.exe'}, 'win32')).toEqual({file: 'C:\\W\\cmd.exe', args: []});
  });

  it('AppImage가 끼운 폴더를 빼고, 한글이 깨지지 않게 언어를 채운다', () => {
    const env = shellEnv({APPDIR: '/tmp/.mount', ARGV0: 'x', PATH: '/tmp/.mount/bin:/usr/bin', LD_LIBRARY_PATH: '/tmp/.mount/usr/lib', ELECTRON_RUN_AS_NODE: '1', CHROME_BIN: '/c'}, 'linux');
    expect(env.PATH).toBe('/usr/bin');
    expect(env).not.toHaveProperty('LD_LIBRARY_PATH');
    expect(env).not.toHaveProperty('ARGV0');
    expect(env).not.toHaveProperty('ELECTRON_RUN_AS_NODE');
    expect(env.CHROME_BIN).toBe('/c');
    expect(env.LANG).toBe('C.UTF-8');
    expect(shellEnv({LANG: 'ko_KR.UTF-8'}, 'darwin').LANG).toBe('ko_KR.UTF-8');
  });

  it('그리기가 밀리면 셸을 멈췄다가 따라잡으면 다시 읽는다', () => {
    const {t, ptys} = fake();
    const {id, cwd} = t.open(100, 30);
    expect(cwd).toBe('/proj');
    expect(ptys[0].opts).toMatchObject({cols: 100, rows: 30, cwd: '/proj'});
    ptys[0].data('x'.repeat(500_000));
    expect(ptys[0].pause).toHaveBeenCalledTimes(1);
    t.ack(id, 300_000);
    expect(ptys[0].resume).not.toHaveBeenCalled();
    t.ack(id, 150_000);
    expect(ptys[0].resume).toHaveBeenCalledTimes(1);
  });

  it('페이지를 다시 읽으면 켜진 셸과 지난 글을 이어받고, 닫은 셸은 끝낸다', () => {
    const {t, ptys, onExit} = fake();
    const a = t.open(80, 24, 'Claude').id, b = t.open(80, 24).id;
    ptys[0].data('안녕');
    expect(t.list()[0]).toEqual({id: a, title: 'Claude', cwd: '/proj', backlog: '안녕'});
    t.write(b, 42);  // 글이 아니면 버린다
    expect(ptys[1].write).not.toHaveBeenCalled();
    t.close(a);
    ptys[0].exit({exitCode: 1});
    expect(ptys[0].kill).toHaveBeenCalled();
    expect(onExit).not.toHaveBeenCalled();
    ptys[1].exit({exitCode: 0});
    expect(onExit).toHaveBeenCalledWith(b, 0);
    expect(t.list()).toEqual([]);
  });
});

describe('앱 끄기', () => {
  it('닫은 셸이 정말 끝날 때까지 기다리고, 버티면 강제로 끝낸다', async () => {
    const {t, ptys} = fake();
    t.close(t.open(80, 24).id);  // 탭을 막 닫은 셸도 아직 살아 있다
    t.open(80, 24);
    expect(t.busy).toBe(true);
    let done = false;
    const end = t.finish(1000).then(() => {done = true;});
    ptys[0].exit({exitCode: 0});
    await new Promise((r) => setTimeout(r, 20));
    expect(done).toBe(false);
    ptys[1].exit({exitCode: 0});
    await end;
    expect(t.busy).toBe(false);

    t.open(80, 24);
    ptys[2].kill = vi.fn((signal?: string) => {if (signal || process.platform === 'win32' && ptys[2].kill.mock.calls.length > 1) ptys[2].exit({exitCode: 9});});
    await t.finish(20);
    expect(ptys[2].kill).toHaveBeenCalledTimes(2);
    expect(t.busy).toBe(false);
  });
});

describe('MCP 더하기 명령', () => {
  const mac = {packaged: true, resources: '/Applications/Prism Engine.app/Contents/Resources', appRoot: '/x', home: '/Users/me'};
  const real = '/Applications/Prism Engine.app/Contents/Resources/mcp/server.mjs';
  it('설치된 자리를 알리고, 켤 때마다 바뀌는 자리는 피한다', () => {
    expect(mcpServerFile(mac)).toBe(real);
    expect(mcpServerFile({...mac, resources: '/private/var/folders/a/AppTranslocation/B/d/Prism Engine.app/Contents/Resources'})).toBe(real);
    expect(mcpServerFile({...mac, resources: '/tmp/.mount_x/resources', home: '/home/me', appImage: '/home/me/P.AppImage'})).toBe('/home/me/.prism/mcp/server.mjs');
    expect(mcpServerFile({...mac, packaged: false, appRoot: '/repo/editor-app'})).toBe('/repo/mcp/server.mjs');
  });
  it('빈칸 있는 경로를 따옴표로 묶는다', () => {
    const [claude, codex] = mcpAddCommands(real, '/Users/me/.prism/mcp-token');
    expect(claude.command).toBe(`claude mcp add --scope user prism -- node "${real}" --token-file "/Users/me/.prism/mcp-token"`);
    expect(codex.command).toContain('codex mcp add prism -- node "');
  });
});

describe('AI 도구에 MCP 더하기', () => {
  const make = () => {
    const home = mkdtempSync(path.join(tmpdir(), 'prism-ai-'));
    const write = (rel: string, text: string) => {
      mkdirSync(path.dirname(path.join(home, rel)), {recursive: true});
      writeFileSync(path.join(home, rel), text);
    };
    const tools = new AiTools({home, appData: path.join(home, 'appData'), platform: 'linux'}, {server: '/app/mcp/server.mjs', tokenFile: '/t'});
    const state = (id: string) => tools.list().find((t) => t.id === id)!.state;
    return {home, write, tools, state, read: (rel: string) => readFileSync(path.join(home, rel), 'utf8')};
  };

  it('다른 서버와 설정은 그대로 두고 prism 칸만 더하고 뺀다. 원본은 옆에 남긴다', () => {
    const {write, tools, state, read} = make();
    const before = '{\n    "theme": "x",\n    "mcpServers": {"other": {"command": "a"}}\n}';
    write('.cursor/mcp.json', before);
    expect(state('cursor')).toBe('none');
    tools.set('cursor', true);
    expect(JSON.parse(read('.cursor/mcp.json'))).toEqual({theme: 'x', mcpServers: {other: {command: 'a'},
      prism: {command: 'node', args: ['/app/mcp/server.mjs', '--token-file', '/t']}}});
    expect(read('.cursor/mcp.json')).toContain('\n    "theme"');
    expect(read('.cursor/mcp.json.before-prism')).toBe(before);
    expect(state('cursor')).toBe('added');
    tools.set('cursor', false);
    expect(JSON.parse(read('.cursor/mcp.json'))).toEqual(JSON.parse(before));
  });

  it('도구마다 다른 꼴로 쓰고, 빈 파일도 받는다', () => {
    const {write, tools, read} = make();
    write('.copilot/mcp-config.json', '');
    write('appData/Code/User/settings.json', '{}');
    tools.set('copilot', true);
    tools.set('vscode', true);
    expect(JSON.parse(read('.copilot/mcp-config.json')).mcpServers.prism).toMatchObject({type: 'local', tools: ['*'], command: 'node'});
    expect(JSON.parse(read('appData/Code/User/mcp.json')).servers.prism).toMatchObject({type: 'stdio', command: 'node'});
  });

  it('읽지 못하는 파일은 고치지 않고, 없는 도구와 모르는 이름은 거절한다', () => {
    const {home, write, tools, state} = make();
    const odd = '{ // 주석\n "mcpServers": {} }';
    write('.kiro/settings/mcp.json', odd);
    expect(() => tools.set('kiro', true)).toThrow('고치지 않았음');
    expect(readFileSync(path.join(home, '.kiro/settings/mcp.json'), 'utf8')).toBe(odd);
    expect(state('qwen')).toBe('missing');
    expect(() => tools.set('qwen', true)).toThrow('없음');
    expect(existsSync(path.join(home, '.qwen'))).toBe(false);
    expect(() => tools.set('../x', true)).toThrow('모르는 도구');
    expect(() => tools.set('claude', true)).toThrow('모르는 도구');  // 제 명령으로만
  });

  it('Claude Code와 Codex는 적힌 설정에서 상태를 읽고, 옛 경로면 빼고 다시 더한다', () => {
    const {write, tools, state} = make();
    write('.claude.json', JSON.stringify({mcpServers: {prism: {command: 'node', args: ['/old/server.mjs']}}}));
    write('.codex/config.toml', '[mcp_servers.a]\ncommand = "x"\n\n[mcp_servers.prism]\ncommand = "node"\nargs = ["/app/mcp/server.mjs", "--token-file", "/t"]\n\n[other]\nk = 1\n');
    expect(state('claude')).toBe('old');
    expect(tools.list().find((t) => t.id === 'claude')!.command).toMatch(/^claude mcp remove --scope user prism && claude mcp add /);
    expect(state('codex')).toBe('added');
    write('.codex/config.toml', '[mcp_servers.prism]\ncommand = "node"\nargs = ["/old"]\n[other]\nx = "/app/mcp/server.mjs"\n');
    expect(state('codex')).toBe('old');
  });
});
