// 엔진 스키마 한 칸을 화면 칸으로: 종류, 색, 범위
export interface FieldSchema {
  type?: string | string[];
  title?: string;
  description?: string;
  enum?: unknown[];
  minimum?: number;
  maximum?: number;
  items?: FieldSchema;
  minItems?: number;
  maxItems?: number;
  'x-unit'?: string;
  'x-widget'?: string;
  'x-hidden'?: boolean;
}

/** 칸 종류: 스키마에서 고른다 */
export function fieldKind(s: FieldSchema | undefined, value: unknown): string {
  const t = Array.isArray(s?.type) ? s!.type[0] : s?.type;
  if (s?.['x-widget'] === 'color') return 'color';
  if (s?.['x-widget'] === 'code') return 'code';
  if (s?.['x-widget'] === 'script' || s?.['x-widget'] === 'script-values') return s['x-widget'];
  if (s?.enum) return 'enum';
  if (t === 'boolean' || (!t && typeof value === 'boolean')) return 'bool';
  if (t === 'number' || t === 'integer' || (!t && typeof value === 'number')) return 'number';
  if (t === 'string' || (!t && typeof value === 'string')) return 'text';
  if (t === 'array' && (s?.items?.type === 'number' || s?.items?.type === 'integer') && (s?.maxItems ?? 0) <= 4 && (s?.maxItems ?? 0) >= 2)
    return 'vector';
  if (!t && Array.isArray(value) && value.length >= 2 && value.length <= 4 && value.every((v) => typeof v === 'number')) return 'vector';
  return 'json';
}

/** 0..1 값 [r,g,b] ↔ #rrggbb (값 그대로, 색 공간 변환 없음: ImGui 판 칸과 같은 값) */
export function toHex(v: unknown): string {
  const a = Array.isArray(v) ? v : [0, 0, 0];
  return '#' + [0, 1, 2].map((i) => Math.round(Math.min(1, Math.max(0, Number(a[i]) || 0)) * 255).toString(16).padStart(2, '0')).join('');
}
export function fromHex(hex: string, prev: unknown): number[] {
  const out = [1, 3, 5].map((i) => Math.round((parseInt(hex.slice(i, i + 2), 16) / 255) * 1000) / 1000);
  return Array.isArray(prev) && prev.length === 4 ? [...out, Number(prev[3])] : out;
}

export function clamp(v: number, s?: FieldSchema): number {
  let x = v;
  if (s?.minimum !== undefined) x = Math.max(s.minimum, x);
  if (s?.maximum !== undefined) x = Math.min(s.maximum, x);
  if ((Array.isArray(s?.type) ? s!.type[0] : s?.type) === 'integer') x = Math.round(x);
  return x;
}
