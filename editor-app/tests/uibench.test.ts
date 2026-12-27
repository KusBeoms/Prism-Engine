import {describe, expect, it} from 'vitest';
import {composeDocument, getDeclarations, resolveRef, scriptFor, selectorsFor, setDeclaration} from '../src/features/ui/compose.js';
import {tsToJs} from '../src/code/ts.js';
import {compileChanged, hashText} from '../src/features/ui/service.js';
import {TOUCH} from '../src/app/touch.js';
import {runtimeWith} from '../src/features/ui/runtime.js';
import type {Engine} from '../src/app/engine.js';

describe('2D 화면 묶기', () => {
  it('상대 경로는 진입 파일 폴더 기준이고 밖으로 못 나간다', () => {
    expect(resolveRef('index.html', 'style.css')).toBe('style.css');
    expect(resolveRef('menu/index.html', './a/b.css')).toBe('menu/a/b.css');
    expect(resolveRef('menu/index.html', '../x.css')).toBe('x.css');
    expect(resolveRef('index.html', '../x.css')).toBeNull();
    expect(resolveRef('index.html', 'https://a.b/c.css')).toBeNull();
    expect(resolveRef('index.html', '/abs.css')).toBeNull();
  });

  it('TS는 타입만 지우고, 틀리면 파일 이름이 든 오류', () => {
    const js = tsToJs('const n: number = 3;\nexport function f(a: string): string { return a; }');
    expect(js).toContain('const n = 3');
    expect(js).not.toContain(': number');
    expect(() => tsToJs('const = ;', 'bad.ts')).toThrow(/bad\.ts/);
  });

  it('link·script·svg를 글로 넣고 다리를 head 맨 앞에', () => {
    const files = {
      'index.html': '<!doctype html><html><head><link rel="stylesheet" href="style.css"></head><body><img src="logo.svg"><script type="module" src="app.js"></script></body></html>',
      'style.css': 'body{color:red}',
      'app.ts': 'const x: number = 1; console.log(x);',
      'app.js': 'OLD',
      'logo.svg': '<svg/>',
    };
    const {html, problems} = composeDocument(files, 'index.html', 'BOOT()');
    expect(problems).toEqual([]);
    expect(html.indexOf('BOOT()')).toBeLessThan(html.indexOf('body{color:red}'));
    expect(html).toContain('<style data-file="style.css">body{color:red}</style>');
    expect(html).toContain('const x = 1');  // .js 대신 짝 .ts를 바꾼 것
    expect(html).not.toContain('OLD');
    expect(html).toContain('type="module"');
    expect(html).toContain('data:image/svg+xml');
  });

  it('없는 파일과 TS 오류는 problems에', () => {
    const r = composeDocument({'index.html': '<link rel="stylesheet" href="x.css"><script src="a.js"></script>', 'a.ts': 'let = ;'}, 'index.html', '');
    expect(r.problems.length).toBe(2);
    // 막아 둔 화면: 정책이 화면 글보다 먼저 서고, 화면의 스크립트에는 nonce가 없다
    const off = composeDocument({'i.html': '<!doctype html><script src="a.js"></script><img onerror="x()">', 'a.js': 'x()'}, 'i.html', 'BOOT()', false).html;
    expect(off).toMatch(/^<!doctype html><meta http-equiv="Content-Security-Policy" content="script-src 'nonce-([^']+)'"><script nonce="\1"/);
    expect(off.match(/nonce="/g)).toHaveLength(1);
    expect(composeDocument({}, 'index.html', '').problems[0]).toMatch(/진입 파일/);
  });

  it('스크립트 안 </script>는 끊기지 않게 바꾼다', () => {
    expect(scriptFor({'a.js': 'x("</script>")'}, 'a.js')).toBe('x("</script>")');
    const {html} = composeDocument({'i.html': '<script src="a.js"></script>', 'a.js': 'x("</script>")'}, 'i.html', '');
    expect(html).toContain('x("<\\/script>")');
  });

  it('다리 글은 함수 하나를 부른다', () => {
    expect(runtimeWith(TOUCH).startsWith('(function')).toBe(true);
    expect(runtimeWith(TOUCH)).toContain('prism');
  });
});

describe('스타일 규칙 고치기', () => {
  const css = '/* 머리 */\nhtml, body { margin: 0; }\n#hud {\n  color: #fff;\n  top: 16px;\n}\n@media (max-width: 400px) { #hud { top: 4px; } }\n';
  it('맨 위 규칙의 선언을 읽는다 (@media 안은 빼고)', () => {
    expect(getDeclarations(css, '#hud')).toEqual({color: '#fff', top: '16px'});
    expect(getDeclarations(css, '.none')).toEqual({});
  });
  it('바꾸고, 더하고, 빈 값이면 빼고, 없는 규칙은 끝에 만든다', () => {
    let next = setDeclaration(css, '#hud', 'color', 'red');
    expect(getDeclarations(next, '#hud').color).toBe('red');
    expect(next).toContain('@media (max-width: 400px) { #hud { top: 4px; } }');
    next = setDeclaration(next, '#hud', 'gap', '8px');
    expect(getDeclarations(next, '#hud').gap).toBe('8px');
    next = setDeclaration(next, '#hud', 'top', '');
    expect(getDeclarations(next, '#hud').top).toBeUndefined();
    next = setDeclaration(next, '.score', 'padding', '4px');
    expect(next.trimEnd().endsWith('.score { padding: 4px; }')).toBe(true);
    expect(() => setDeclaration(css, '#hud', 'color', 'red; x: y')).toThrow();
    expect(() => setDeclaration(css, '#hud', 'co lor', 'red')).toThrow();
  });
  it('선택자 후보: id, 클래스, 경로', () => {
    expect(selectorsFor({id: 'hud', classes: ['a', '1bad'], path: 'body > main'})).toEqual(['#hud', '.a', 'body > main']);
  });
});

describe('TS를 바꾼 JS 넣기', () => {
  it('바뀐 .ts만 ui.file.compiled로', () => {
    const calls: [string, unknown][] = [];
    const engine = {tryCall: (name: string, args: unknown) => {
      calls.push([name, args]);
      return {ok: true, result: {}};
    }} as unknown as Engine;
    const out = tsToJs('const a: number = 1;');
    const n = compileChanged(engine, [{name: 'hud', entry: 'index.html', visible: true,
      files: {'app.ts': 'const a: number = 1;', 'app.js': out, 'b.ts': 'let b: string = "";', 'x.d.ts': 'declare const y: number;'}}]);
    expect(n).toBe(1);
    expect(calls[0][0]).toBe('ui.file.compiled');
    expect((calls[0][1] as {path: string}).path).toBe('b.js');
  });
  it('해시는 글이 같으면 같다', () => {
    expect(hashText('abc')).toBe(hashText('abc'));
    expect(hashText('abc')).not.toBe(hashText('abd'));
  });
});
