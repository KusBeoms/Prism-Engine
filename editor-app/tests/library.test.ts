import {describe, expect, it} from 'vitest';
import {fetchLabel} from '../src/features/assets/library.js';

describe('재질 라이브러리', () => {
  it('받기 전에 크기를 보이고, 받아 둔 것은 다시 받는다고 하지 않는다', () => {
    const it0 = {cached: false, fetching: false, material: ''};
    expect(fetchLabel({...it0, bytes: 2 * 1024 * 1024})).toMatch(/받기 \(2(\.0)? MB\)/);
    expect(fetchLabel(it0)).toBe('받기 (크기 모름)');
    expect(fetchLabel({...it0, cached: true, bytes: 0})).toContain('받아 둠');
    expect(fetchLabel({...it0, fetching: true, bytes: 5})).toBe('받는 중…');
  });
});
