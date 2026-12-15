// 명령 입력 스키마: JSON Schema의 작은 부분집합과 검증기.
// 에디터의 입력 칸과 MCP 도구의 inputSchema가 모두 이 정의 하나에서 나온다.
// 핫 패스용이 아니다. 명령을 부를 때(사람·에이전트가 편집할 때)만 돈다.

export type JsonSchema =
  | {type: 'number' | 'integer'; title?: string; description?: string; minimum?: number; maximum?: number; default?: number; enum?: number[]}
  | {type: 'string'; title?: string; description?: string; enum?: string[]; default?: string; maxLength?: number; pattern?: string}
  | {type: 'boolean'; title?: string; description?: string; default?: boolean}
  | {type: 'array'; title?: string; description?: string; items: JsonSchema; minItems?: number; maxItems?: number}
  | ObjectSchema;

export interface ObjectSchema {
  type: 'object';
  title?: string;
  description?: string;
  properties: Record<string, JsonSchema>;
  required?: string[];
  additionalProperties?: boolean;
}

export const emptyObject: ObjectSchema = {type: 'object', properties: {}, additionalProperties: false};

/** 값이 스키마에 맞는지 본다. 틀린 곳마다 "경로: 이유" 문자열을 돌려준다(비어 있으면 통과). */
export function validate(schema: JsonSchema, value: unknown, path = '$'): string[] {
  const errors: string[] = [];
  check(schema, value, path, errors);
  return errors;
}

function check(s: JsonSchema, v: unknown, path: string, out: string[]): void {
  switch (s.type) {
    case 'number':
    case 'integer':
      if (typeof v !== 'number' || !Number.isFinite(v)) { out.push(`${path}: 숫자가 아님`); return; }
      if (s.type === 'integer' && !Number.isInteger(v)) out.push(`${path}: 정수가 아님`);
      if (s.minimum !== undefined && v < s.minimum) out.push(`${path}: ${s.minimum}보다 작음`);
      if (s.maximum !== undefined && v > s.maximum) out.push(`${path}: ${s.maximum}보다 큼`);
      if (s.enum && !s.enum.includes(v)) out.push(`${path}: 허용값 ${s.enum.join(', ')} 중 하나가 아님`);
      return;
    case 'string':
      if (typeof v !== 'string') { out.push(`${path}: 문자열이 아님`); return; }
      if (s.enum && !s.enum.includes(v)) out.push(`${path}: 허용값 ${s.enum.join(', ')} 중 하나가 아님`);
      if (s.maxLength !== undefined && v.length > s.maxLength) out.push(`${path}: ${s.maxLength}자보다 김`);
      if (s.pattern !== undefined && !new RegExp(s.pattern).test(v)) out.push(`${path}: 형식(${s.pattern})과 다름`);
      return;
    case 'boolean':
      if (typeof v !== 'boolean') out.push(`${path}: 참/거짓이 아님`);
      return;
    case 'array':
      if (!Array.isArray(v)) { out.push(`${path}: 배열이 아님`); return; }
      if (s.minItems !== undefined && v.length < s.minItems) out.push(`${path}: 항목이 ${s.minItems}개보다 적음`);
      if (s.maxItems !== undefined && v.length > s.maxItems) out.push(`${path}: 항목이 ${s.maxItems}개보다 많음`);
      if (s.items) v.forEach((item, i) => check(s.items, item, `${path}[${i}]`, out));
      return;
    case 'object': {
      if (typeof v !== 'object' || v === null || Array.isArray(v)) { out.push(`${path}: 객체가 아님`); return; }
      const obj = v as Record<string, unknown>;
      // undefined는 JSON으로 보내면 사라지는 값이라 없는 것으로 본다.
      for (const key of s.required ?? []) if (obj[key] === undefined) out.push(`${path}.${key}: 필수 값이 없음`);
      for (const [key, val] of Object.entries(obj)) {
        if (val === undefined) continue;
        const prop = s.properties?.[key];  // C++ 명령 스키마는 properties 없이 type: object만 줄 때가 있다
        if (prop) check(prop, val, `${path}.${key}`, out);
        else if (s.additionalProperties === false) out.push(`${path}.${key}: 모르는 값`);
      }
      return;
    }
  }
}

/** 스키마의 default 값을 채운 새 객체를 만든다. 에디터가 입력 칸 초기값으로 쓴다. */
export function withDefaults(schema: ObjectSchema, input: Record<string, unknown> = {}): Record<string, unknown> {
  const out: Record<string, unknown> = {...input};
  for (const [key, prop] of Object.entries(schema.properties ?? {})) {
    if (out[key] === undefined && 'default' in prop && prop.default !== undefined) out[key] = prop.default;
  }
  return out;
}
