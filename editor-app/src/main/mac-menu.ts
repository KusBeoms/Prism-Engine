// macOS 시스템 메뉴바: 페이지가 정한 메뉴(파일·편집·만들기·창·도움말)를 그대로 옮겨 만든다.
// 메뉴 내용은 페이지(src/app/main.ts) 한 곳에만 있고, 고르면 자리 번호("메뉴.항목")를 페이지에 돌려준다.
import type {MenuItemConstructorOptions} from 'electron';
import type {MenuSpec} from '../app/platform.js';

/** 페이지의 단축키 글 → 메뉴바 단축키. 조합 키가 없는 것(Delete)은 글 입력을 가로채므로 달지 않는다 */
export function accelerator(keys?: string): string | undefined {
  return keys?.startsWith('Ctrl+') ? `CmdOrCtrl+${keys.slice(5)}` : undefined;
}

export function macMenuTemplate(menus: MenuSpec[], pick: (id: string, byKey: boolean) => void): MenuItemConstructorOptions[] {
  const sep: MenuItemConstructorOptions = {type: 'separator'};
  // 운영체제가 해야 하는 일: 글 칸의 잘라내기·복사·붙여넣기, 창 닫기·최소화
  const extra: Record<string, MenuItemConstructorOptions[]> = {
    '파일': [sep, {role: 'close', label: '창 닫기'}],
    '편집': [sep, {role: 'cut', label: '잘라내기'}, {role: 'copy', label: '복사'}, {role: 'paste', label: '붙여넣기'}],
    '창': [sep, {role: 'minimize', label: '최소화'}, {role: 'togglefullscreen', label: '전체 화면'}, {role: 'toggleDevTools', label: '개발자 도구'}],
  };
  return [{role: 'appMenu'}, ...menus.map((m, mi): MenuItemConstructorOptions => ({
    label: m.title,
    submenu: [...m.items.map((it, i): MenuItemConstructorOptions => it.sep ? sep : {
      id: `${mi}.${i}`, label: it.label, enabled: it.enabled, accelerator: accelerator(it.keys),
      click: (_item, _win, e) => pick(`${mi}.${i}`, !!e?.triggeredByAccelerator),
    }), ...(extra[m.title] ?? [])],
  }))];
}
