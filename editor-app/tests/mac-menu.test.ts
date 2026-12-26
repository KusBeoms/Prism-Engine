// @vitest-environment happy-dom
// macOS 시스템 메뉴바: 페이지 메뉴를 옮긴 틀, 단축키, 고르기, 글 입력 칸에서의 단축키
import {describe, expect, it} from 'vitest';
import {accelerator, macMenuTemplate} from '../src/main/mac-menu.js';
import {nativeMenuBar, type Menu} from '../src/app/shell.js';
import {electronPlatform, type MenuSpec, type PrismHost} from '../src/app/platform.js';

const spec: MenuSpec[] = [
  {title: '파일', items: [{label: '새 씬', keys: 'Ctrl+N', enabled: true}]},
  {title: '편집', items: [{label: '되돌리기', keys: 'Ctrl+Z', enabled: true}, {label: '', sep: true, enabled: true}, {label: '지우기', keys: 'Delete', enabled: false}]},
];

describe('macOS 시스템 메뉴바', () => {
  it('조합 키만 메뉴바 단축키로 단다', () => {
    expect(accelerator('Ctrl+Shift+S')).toBe('CmdOrCtrl+Shift+S');
    expect(accelerator('Delete')).toBeUndefined();
    expect(accelerator()).toBeUndefined();
  });
  it('앱 메뉴 다음에 페이지 메뉴가 차례로 오고, 고르면 자리 번호를 준다', () => {
    const picked: unknown[] = [];
    const t = macMenuTemplate(spec, (id, byKey) => picked.push([id, byKey]));
    expect(t[0].role).toBe('appMenu');
    expect(t.slice(1).map((m) => m.label)).toEqual(['파일', '편집']);
    const edit = t[2].submenu as Electron.MenuItemConstructorOptions[];
    expect(edit[2]).toMatchObject({id: '1.2', label: '지우기', enabled: false});
    expect(edit.map((i) => i.role).filter(Boolean)).toEqual(['cut', 'copy', 'paste']);
    edit[0].click!({} as never, undefined, {triggeredByAccelerator: true} as never);
    expect(picked).toEqual([['1.0', true]]);
  });
  it('켜짐이 바뀔 때만 다시 보내고, 글 칸의 Cmd+A는 글을 고른다', () => {
    let on = false, ran = 0, pick: (id: string, byKey: boolean) => void = () => {};
    const sent: MenuSpec[][] = [];
    const menus: Menu[] = [{title: '편집', items: [{label: '모두 고르기', keys: 'Ctrl+A', action: () => {ran++;}, enabled: () => on}]}];
    const sync = nativeMenuBar(menus, {set: (m) => sent.push(m), onPick: (fn) => {pick = fn;}});
    sync();
    expect(sent.length).toBe(1);
    pick('0.0', false);
    expect(ran).toBe(0);  // 꺼져 있다
    on = true;
    sync();
    expect(sent.at(-1)![0].items[0].enabled).toBe(true);
    const input = document.createElement('input');
    input.value = '이름';
    document.body.append(input);
    input.focus();
    pick('0.0', true);
    expect([ran, input.selectionStart, input.selectionEnd]).toEqual([0, 0, 2]);
    input.blur();
    pick('0.0', true);
    expect(ran).toBe(1);
  });
  it('macOS에서만 시스템 메뉴바를 쓴다', () => {
    const host = (platform: string) => ({platform, setNativeMenu() {}, onNativeMenu() {}}) as unknown as PrismHost;
    expect(electronPlatform(host('darwin')).nativeMenu).toBeDefined();
    expect(electronPlatform(host('linux')).nativeMenu).toBeUndefined();
    expect(electronPlatform(host('win32')).nativeMenu).toBeUndefined();
  });
  it('끝내기·개발자 도구는 macOS가 아닐 때만 창 위 띠의 메뉴에 둔다', () => {
    const host = (platform: string) => ({platform, quit() {}, toggleDevTools() {}}) as unknown as PrismHost;
    expect(electronPlatform(host('win32')).appMenu).toBeDefined();
    expect(electronPlatform(host('linux')).appMenu).toBeDefined();
    expect(electronPlatform(host('darwin')).appMenu).toBeUndefined();
  });
});
