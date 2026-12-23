// 2D 화면 작업대: 화면 파일(HTML·CSS·TS)을 미리보기 문서 하나로 묶고, 스타일 칸이 CSS 규칙을 고친다.
// 미리보기는 격리된 iframe(ui-preview.html, 다른 출처) 안에서 돈다. 그래서 파일을 참조하는 link·script를
// 그 글로 바꿔 넣고, TS는 sucrase로 타입만 지운 JS로 바꾼다. 같은 변환이 앱(prism_app)용 .js도 만든다.
import {transform} from 'sucrase';

export type ScreenFiles = Record<string, string>;

/** TS → JS (타입만 지운다. import·export와 최신 문법은 그대로 둔다). 틀리면 줄 번호가 든 오류를 던진다 */
export function tsToJs(code: string, file = 'app.ts'): string {
  try {
    return transform(code, {transforms: ['typescript'], disableESTransforms: true, filePath: file}).code;
  } catch (e) {
    throw new Error(`${file}: ${(e as Error).message}`);
  }
}

/** 상대 경로를 진입 파일 폴더 기준으로 푼다. 밖(http:, data:, /로 시작)이나 폴더 밖이면 null */
export function resolveRef(base: string, ref: string): string | null {
  if (!ref || /^[a-z][a-z0-9+.-]*:/i.test(ref) || ref.startsWith('/') || ref.startsWith('#')) return null;
  const clean = ref.split(/[?#]/)[0];
  const parts = base.split('/').slice(0, -1);
  for (const p of clean.split('/')) {
    if (p === '' || p === '.') continue;
    if (p === '..') {
      if (!parts.length) return null;
      parts.pop();
    } else parts.push(p);
  }
  return parts.join('/');
}

const attr = (tag: string, name: string) => tag.match(new RegExp(`\\b${name}\\s*=\\s*("([^"]*)"|'([^']*)'|([^\\s>]+))`, 'i'));
const attrValue = (m: RegExpMatchArray | null) => (m ? (m[2] ?? m[3] ?? m[4] ?? '') : null);
const escapeScript = (code: string) => code.replace(/<\/script/gi, '<\\/script');
const escapeStyle = (css: string) => css.replace(/<\/style/gi, '<\\/style');

/** 화면 파일 하나의 JS: .js를 찾으면 짝 .ts가 있으면 그것을 바꾼 것, 없으면 .js 그대로 */
export function scriptFor(files: ScreenFiles, path: string): string | null {
  if (path.endsWith('.js')) {
    const ts = path.slice(0, -3) + '.ts';
    if (ts in files) return tsToJs(files[ts], ts);
  }
  if (path.endsWith('.ts') && path in files) return tsToJs(files[path], path);
  return path in files ? files[path] : null;
}

/**
 * 진입 HTML과 화면 파일로 미리보기 문서를 만든다.
 * - <link rel=stylesheet href=X> → <style data-file=X>(X 글)
 * - <script src=Y> → <script data-file=Y>(Y를 바꾼 JS) — .js 짝 .ts가 있으면 그것을 바꿔 쓴다
 * - img·source의 src가 화면의 .svg면 data: 주소로
 * - runtime(미리보기 다리)을 <head> 맨 앞에 넣는다
 * - scripts가 거짓이면 화면의 스크립트를 하나도 돌리지 않는다(연 파일에 든 것을 사람이 켜기 전): 미리보기 다리만 nonce로 허락한다
 * 못 찾은 파일은 그대로 두고 problems에 적는다.
 */
export function composeDocument(files: ScreenFiles, entry: string, runtime: string, scripts = true): {html: string; problems: string[]} {
  const problems: string[] = [];
  let html = files[entry];
  if (html === undefined) return {html: `<!doctype html><p>진입 파일이 없음: ${entry}</p>`, problems: [`진입 파일이 없음: ${entry}`]};
  html = html.replace(/<link\b[^>]*>/gi, (tag) => {
    if (!/\brel\s*=\s*["']?stylesheet/i.test(tag)) return tag;
    const href = attrValue(attr(tag, 'href'));
    const path = href === null ? null : resolveRef(entry, href);
    if (!path) return tag;
    if (!(path in files)) {
      problems.push(`스타일 파일이 없음: ${path}`);
      return tag;
    }
    return `<style data-file="${path}">${escapeStyle(files[path])}</style>`;
  });
  html = html.replace(/<script\b([^>]*)>\s*<\/script>/gi, (tag, attrs: string) => {
    const src = attrValue(attr(`<x ${attrs}>`, 'src'));
    const path = src === null ? null : resolveRef(entry, src);
    if (!path) return tag;
    let code: string | null;
    try {
      code = scriptFor(files, path);
    } catch (e) {
      problems.push((e as Error).message);
      return '';
    }
    if (code === null) {
      problems.push(`스크립트 파일이 없음: ${path}`);
      return tag;
    }
    const type = attrValue(attr(`<x ${attrs}>`, 'type'));
    return `<script${type ? ` type="${type}"` : ''} data-file="${path}">${escapeScript(code)}</script>`;
  });
  html = html.replace(/(<(?:img|source)\b[^>]*\bsrc\s*=\s*)("([^"]*)"|'([^']*)')/gi, (all, pre: string, _q, a?: string, b?: string) => {
    const path = resolveRef(entry, a ?? b ?? '');
    if (!path || !path.endsWith('.svg') || !(path in files)) return all;
    return `${pre}"data:image/svg+xml;charset=utf-8,${encodeURIComponent(files[path])}"`;
  });
  if (!scripts) {
    const nonce = crypto.randomUUID();
    // 문서 맨 앞에 두어, 화면 글이 무엇이든 그보다 먼저 정책이 선다
    html = `<!doctype html><meta http-equiv="Content-Security-Policy" content="script-src 'nonce-${nonce}'"><script nonce="${nonce}" data-prism-runtime>${escapeScript(runtime)}</script>${html.replace(/<!doctype[^>]*>/i, '')}`;
    return {html, problems};
  }
  const boot = `<script data-prism-runtime>${escapeScript(runtime)}</script>`;
  if (/<head[^>]*>/i.test(html)) html = html.replace(/<head[^>]*>/i, (h) => `${h}${boot}`);
  else if (/<html[^>]*>/i.test(html)) html = html.replace(/<html[^>]*>/i, (h) => `${h}<head>${boot}</head>`);
  else html = boot + html;
  return {html, problems};
}

// ---------------------------------------------------------------- CSS 규칙 고치기

interface Rule {selector: string; start: number; end: number; body: string}

/** 맨 위 단계 규칙들 (@media 같은 묶음 안은 건드리지 않는다) */
function topRules(css: string): Rule[] {
  const out: Rule[] = [];
  let depth = 0;
  let selStart = 0;
  let bodyStart = -1;
  for (let i = 0; i < css.length; ++i) {
    const c = css[i];
    if (c === '/' && css[i + 1] === '*') {
      const e = css.indexOf('*/', i + 2);
      i = e < 0 ? css.length : e + 1;
      if (depth === 0) selStart = i + 1;
      continue;
    }
    if (c === '{') {
      if (depth === 0) bodyStart = i + 1;
      ++depth;
    } else if (c === '}') {
      --depth;
      if (depth === 0) {
        const selector = css.slice(selStart, bodyStart - 1).trim();
        if (!selector.startsWith('@')) out.push({selector, start: selStart, end: i + 1, body: css.slice(bodyStart, i)});
        selStart = i + 1;
      }
      if (depth < 0) depth = 0;
    }
  }
  return out;
}

function parseBody(body: string): [string, string][] {
  return body.split(';').map((d) => d.trim()).filter(Boolean).flatMap((d) => {
    const k = d.indexOf(':');
    return k > 0 ? [[d.slice(0, k).trim().toLowerCase(), d.slice(k + 1).trim()] as [string, string]] : [];
  });
}

const norm = (s: string) => s.replace(/\s+/g, ' ').trim();

/** selector와 똑같은 규칙의 선언들 (여럿이면 뒤 것이 이긴다) */
export function getDeclarations(css: string, selector: string): Record<string, string> {
  const out: Record<string, string> = {};
  for (const r of topRules(css))
    if (r.selector.split(',').map(norm).includes(norm(selector)) && !r.selector.includes(','))
      for (const [k, v] of parseBody(r.body)) out[k] = v;
  return out;
}

/** selector 규칙의 prop을 value로 (빈 값이면 지운다). 규칙이 없으면 끝에 더한다 */
export function setDeclaration(css: string, selector: string, prop: string, value: string): string {
  prop = prop.trim().toLowerCase();
  value = value.trim().replace(/;+$/, '');
  if (!/^-?[a-z][a-z0-9-]*$/.test(prop)) throw new Error(`속성 이름이 맞지 않음: ${prop}`);
  if (/[{};]/.test(value)) throw new Error('값에 { } ; 는 쓸 수 없음');
  const rules = topRules(css).filter((r) => norm(r.selector) === norm(selector));
  const rule = rules.at(-1);
  if (!rule) {
    if (!value) return css;
    const sep = css.length && !css.endsWith('\n') ? '\n' : '';
    return `${css}${sep}${selector} { ${prop}: ${value}; }\n`;
  }
  const decls = parseBody(rule.body);
  const i = decls.findIndex(([k]) => k === prop);
  if (i >= 0) {
    if (value) decls[i][1] = value;
    else decls.splice(i, 1);
  } else if (value) decls.push([prop, value]);
  const multi = rule.body.includes('\n');
  const body = decls.length === 0 ? ' ' : multi ? `\n${decls.map(([k, v]) => `  ${k}: ${v};`).join('\n')}\n` : ` ${decls.map(([k, v]) => `${k}: ${v};`).join(' ')} `;
  const lead = css.slice(rule.start, rule.end).match(/^\s*/)?.[0] ?? '';
  return css.slice(0, rule.start) + `${lead}${rule.selector} {${body}}` + css.slice(rule.end);
}

/** 고른 요소를 가리킬 선택자 후보: #id, .클래스, 경로(body > div:nth-child(2)) */
export function selectorsFor(el: {id: string; classes: string[]; path: string}): string[] {
  const out: string[] = [];
  if (el.id && /^[A-Za-z_][\w-]*$/.test(el.id)) out.push(`#${el.id}`);
  for (const c of el.classes) if (/^[A-Za-z_][\w-]*$/.test(c)) out.push(`.${c}`);
  if (el.path) out.push(el.path);
  return out;
}

/** 스타일 칸이 보여 주는 속성들 */
export const STYLE_FIELDS: {prop: string; label: string; hint?: string}[] = [
  {prop: 'color', label: '글자색', hint: '#fff'},
  {prop: 'background', label: '배경', hint: 'rgba(0,0,0,.4)'},
  {prop: 'font-size', label: '글자 크기', hint: '18px'},
  {prop: 'font-weight', label: '굵기', hint: '600'},
  {prop: 'padding', label: '안쪽 여백', hint: '6px 12px'},
  {prop: 'margin', label: '바깥 여백', hint: '0'},
  {prop: 'border-radius', label: '모서리', hint: '8px'},
  {prop: 'width', label: '너비', hint: 'auto'},
  {prop: 'height', label: '높이', hint: 'auto'},
  {prop: 'display', label: '배치', hint: 'flex'},
  {prop: 'gap', label: '사이', hint: '8px'},
  {prop: 'position', label: '자리 기준', hint: 'fixed'},
  {prop: 'top', label: '위', hint: '16px'},
  {prop: 'left', label: '왼쪽', hint: '16px'},
  {prop: 'right', label: '오른쪽'},
  {prop: 'bottom', label: '아래'},
  {prop: 'opacity', label: '불투명도', hint: '1'},
];
