// 공개 API 문서와 TS 타입을 엔진 명령 정의에서 만든다. 손으로 고치지 않는다.
//
//   node tools/gen-api.mjs [--check] [--dump <prism_api_dump 경로> | --input <api.json>]
//
// 원본은 C++ 명령의 설명과 JSON Schema다(prism_api_dump가 찍는다). 이것에서 세 파일을 만든다.
//   docs/api/prism-api.json          기계가 읽는 API 정의 (에디터 코드 편집기 자동완성, 다른 언어 바인딩)
//   docs/api/commands.md             사람이 읽는 명령 문서
//   engine/bindings/ts/prism-api.d.ts TS 타입 (명령 이름 → 인자·결과)
// --check는 파일을 쓰지 않고, 지금 파일이 원본과 다르면 실패한다 (CI).
// 기본 덤프 경로는 build/native/engine/apps/viewer/prism_api_dump.
import {execFileSync} from 'node:child_process';
import {existsSync, mkdirSync, readFileSync, writeFileSync} from 'node:fs';
import {dirname, join} from 'node:path';
import {fileURLToPath} from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const args = process.argv.slice(2);
const check = args.includes('--check');
const opt = (name) => {
  const i = args.indexOf(name);
  return i >= 0 ? args[i + 1] : undefined;
};

function load() {
  const input = opt('--input');
  if (input) return JSON.parse(readFileSync(input, 'utf8'));
  const dump = opt('--dump') ?? join(root, 'build/native/engine/apps/viewer/prism_api_dump');
  if (!existsSync(dump)) throw new Error(`${dump}가 없다. 네이티브 빌드(cmake --build --preset native) 뒤에 돌리거나 --dump·--input을 준다`);
  return JSON.parse(execFileSync(dump, {encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'], maxBuffer: 64 << 20}));
}

// ------------------------------------------------------------------ JSON Schema → TS

const ident = /^[A-Za-z_$][A-Za-z0-9_$]*$/;
const key = (k) => (ident.test(k) ? k : JSON.stringify(k));
const doc = (s) => String(s).replace(/\*\//g, '*\\/');

function range(s) {
  const r = [];
  if (s.minimum !== undefined || s.maximum !== undefined) r.push(`${s.minimum ?? ''}~${s.maximum ?? ''}`);
  if (s.minItems !== undefined && s.minItems === s.maxItems) r.push(`${s.minItems}개`);
  if (s.default !== undefined) r.push(`기본 ${JSON.stringify(s.default)}`);
  if (s['x-unit']) r.push(`단위 ${s['x-unit']}`);
  return r.join(', ');
}

function tsType(s, indent) {
  if (!s || typeof s !== 'object' || Object.keys(s).length === 0) return 'unknown';
  if (s.const !== undefined) return JSON.stringify(s.const);
  if (Array.isArray(s.enum)) return s.enum.map((v) => JSON.stringify(v)).join(' | ');
  const alts = s.anyOf ?? s.oneOf;
  if (Array.isArray(alts)) return alts.map((x) => tsType(x, indent)).join(' | ');
  const t = Array.isArray(s.type) ? s.type : s.type ? [s.type] : [];
  if (t.length > 1) return t.map((one) => tsType({...s, type: one}, indent)).join(' | ');
  switch (t[0]) {
    case 'string': return 'string';
    case 'number': case 'integer': return 'number';
    case 'boolean': return 'boolean';
    case 'null': return 'null';
    case 'array': {
      const item = tsType(s.items, indent);
      if (s.minItems !== undefined && s.minItems === s.maxItems && s.minItems <= 4)
        return `[${Array(s.minItems).fill(item).join(', ')}]`;
      return /[|&]/.test(item) ? `Array<${item}>` : `${item}[]`;
    }
    case 'object': return objectType(s, indent);
    default:
      return s.properties ? objectType(s, indent) : 'unknown';
  }
}

function objectType(s, indent) {
  const props = s.properties ?? {};
  const names = Object.keys(props);
  const extra = s.additionalProperties;
  if (!names.length) {
    if (extra === false) return 'Record<string, never>';
    if (extra && typeof extra === 'object') return `Record<string, ${tsType(extra, indent)}>`;
    return 'Record<string, unknown>';
  }
  const req = new Set(s.required ?? []);
  const pad = '  '.repeat(indent + 1);
  const lines = ['{'];
  for (const n of names) {
    const p = props[n] ?? {};
    const text = [p.title ?? p.description, range(p)].filter(Boolean).join(' — ');
    if (text) lines.push(`${pad}/** ${doc(text)} */`);
    lines.push(`${pad}${key(n)}${req.has(n) ? '' : '?'}: ${tsType(p, indent + 1)};`);
  }
  if (extra && typeof extra === 'object') lines.push(`${pad}[key: string]: ${tsType(extra, indent + 1)} | undefined;`);
  else if (extra !== false) lines.push(`${pad}[key: string]: unknown;`);
  lines.push(`${'  '.repeat(indent)}}`);
  return lines.join('\n');
}

function dts(api) {
  const out = [
    '// 만든 파일: tools/gen-api.mjs가 엔진 명령 정의(prism_api_dump)에서 만든다. 손으로 고치지 않는다.',
    '// 명령 이름 → 인자·결과 타입. 게임 코드와 에디터 코드 편집기가 자동완성에 쓴다 (클라이언트는 prism.ts).',
    `// 엔진 API ${api.engine_api}, 명령 ${api.commands.length}개.`,
    '',
    '/* eslint-disable */',
    'export interface PrismCommands {',
  ];
  for (const c of api.commands) {
    const s = c.schema ?? {};
    const lines = [c.title || c.name, '', c.description, '', `MCP 도구 \`${c.tool}\` · 묶음 ${c.group || '-'}${c.readonly ? ' · 읽기만' : ''}${c.human_only ? ' · 사람만 (MCP 불가)' : ''}`];
    if (c.irreversible) lines.push(`되돌릴 수 없음: ${c.irreversible} (confirm: true가 있어야 돈다)`);
    out.push('  /**');
    for (const l of lines) out.push(`   *${l ? ' ' + doc(l) : ''}`);
    out.push('   */');
    const argsType = objectType({...s, additionalProperties: s.additionalProperties ?? false}, 2);
    const required = (s.required ?? []).length > 0;
    const result = s['x-result'] ? tsType(s['x-result'], 2) : 'unknown';
    out.push(`  ${JSON.stringify(c.name)}: {`);
    out.push(`    args: ${argsType};`);
    out.push(`    result: ${result};`);
    out.push(`    argsRequired: ${required};`);
    out.push(`    readonly: ${!!c.readonly};`);
    out.push('  };');
  }
  out.push('}', '');
  out.push('/** 명령 이름 */');
  out.push('export type PrismCommandName = keyof PrismCommands;');
  out.push('/** 명령 인자 */');
  out.push("export type PrismArgs<K extends PrismCommandName> = PrismCommands[K]['args'];");
  out.push('/** 명령 결과 (스키마에 x-result가 없으면 unknown) */');
  out.push("export type PrismResult<K extends PrismCommandName> = PrismCommands[K]['result'];");
  out.push(`/** 엔진 API 판 (PRISM_ENGINE_API_VERSION) */`);
  out.push(`export declare const PRISM_ENGINE_API: ${api.engine_api};`);
  out.push('');
  return out.join('\n');
}

// ------------------------------------------------------------------ 마크다운

const cell = (s) => String(s ?? '').replace(/\|/g, '\\|').replace(/\n/g, ' ');

function mdType(s) {
  if (!s || typeof s !== 'object') return '';
  if (Array.isArray(s.enum)) return s.enum.map((v) => `\`${JSON.stringify(v)}\``).join(' \\| ');
  if (s.type === 'array') return `${mdType(s.items) || 'any'}[]`;
  if (Array.isArray(s.type)) return s.type.join(' \\| ');
  return s.type ?? (s.anyOf || s.oneOf ? 'any of' : 'any');
}

function markdown(api) {
  const groups = new Map();
  for (const c of api.commands) {
    const g = c.group || '기타';
    if (!groups.has(g)) groups.set(g, []);
    groups.get(g).push(c);
  }
  const names = [...groups.keys()].sort();
  const out = [
    '# Prism Engine 명령 목록',
    '',
    '> 만든 파일: `node tools/gen-api.mjs`가 엔진 명령 정의에서 만든다. 손으로 고치지 않는다. 쓰는 법은 [README](README.md).',
    '',
    `엔진 API ${api.engine_api} · 명령 ${api.commands.length}개. 게임 코드, 에디터, MCP가 같은 명령을 부른다. MCP 도구 이름은 명령 이름의 \`.\`을 \`_\`로 바꾼 것이다.`,
    '',
    '## 묶음',
    '',
    names.map((g) => `[${g}](#${g.toLowerCase().replace(/[^a-z0-9가-힣-]/g, '')}) (${groups.get(g).length})`).join(' · '),
    '',
  ];
  for (const g of names) {
    out.push(`## ${g}`, '');
    for (const c of groups.get(g)) {
      const flags = [c.readonly && '읽기만', c.human_only && '사람만 (MCP 불가)', c.irreversible && `되돌릴 수 없음: ${c.irreversible}`, c.history === false && '기록 안 남김']
        .filter(Boolean);
      out.push(`### \`${c.name}\` ${c.title ? `— ${c.title}` : ''}`.trimEnd(), '');
      out.push(`MCP 도구 \`${c.tool}\`${flags.length ? ' · ' + flags.join(' · ') : ''}`, '');
      if (c.description) out.push(c.description, '');
      const props = c.schema?.properties ?? {};
      const req = new Set(c.schema?.required ?? []);
      const keys = Object.keys(props);
      if (keys.length) {
        out.push('| 인자 | 형식 | 꼭 | 설명 |', '|---|---|---|---|');
        for (const k of keys) {
          const p = props[k] ?? {};
          out.push(`| \`${k}\` | ${cell(mdType(p))} | ${req.has(k) ? '예' : ''} | ${cell([p.title ?? p.description, range(p)].filter(Boolean).join(', '))} |`);
        }
        out.push('');
      } else {
        out.push('인자 없음.', '');
      }
      const res = c.schema?.['x-result'];
      if (res?.properties) {
        out.push('| 결과 | 형식 | 설명 |', '|---|---|---|');
        for (const [k, p] of Object.entries(res.properties)) out.push(`| \`${k}\` | ${cell(mdType(p))} | ${cell(p.description ?? p.title ?? '')} |`);
        out.push('');
      }
    }
  }
  return out.join('\n');
}

// ------------------------------------------------------------------ 쓰기

const api = load();
api.commands.sort((a, b) => (a.name < b.name ? -1 : a.name > b.name ? 1 : 0));
const files = [
  ['docs/api/prism-api.json', JSON.stringify(api, null, 2) + '\n'],
  ['docs/api/commands.md', markdown(api)],
  ['engine/bindings/ts/prism-api.d.ts', dts(api)],
];
let stale = 0;
for (const [rel, text] of files) {
  const path = join(root, rel);
  const now = existsSync(path) ? readFileSync(path, 'utf8') : null;
  if (now === text) continue;
  if (check) {
    console.error(`오래됨: ${rel} (node tools/gen-api.mjs로 다시 만든다)`);
    stale++;
  } else {
    mkdirSync(dirname(path), {recursive: true});
    writeFileSync(path, text);
    console.log(`썼음: ${rel}`);
  }
}
if (stale) process.exit(1);
if (check) console.log(`API 문서가 최신이다 (명령 ${api.commands.length}개)`);
