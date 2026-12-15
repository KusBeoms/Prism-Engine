// 브라우저 테스트 공용 도구.
import {expect} from '@playwright/test';

/** 페이지를 열고 콘솔 오류와 페이지 오류를 모은다. frames 프레임이 그려질 때까지 기다린다. */
export async function openDemo(page, query, frames = 12) {
  const errors = [];
  page.on('console', m => {if (m.type() === 'error') errors.push(m.text());});
  page.on('pageerror', e => errors.push(String(e)));
  await page.goto('/?' + query);
  await page.waitForFunction(n => Number(document.body.dataset.frames ?? 0) >= n, frames, {timeout: 60_000});
  return errors;
}

/** 캔버스를 w×h로 줄여 RGBA 바이트를 받는다(preserveDrawingBuffer가 켜진 ?shot 모드에서). */
export async function canvasPixels(page, w = 192, h = 108) {
  return page.evaluate(([w, h]) => {
    const src = document.querySelector('canvas');
    const c = document.createElement('canvas'); c.width = w; c.height = h;
    const g = c.getContext('2d');
    g.drawImage(src, 0, 0, w, h);
    return Array.from(g.getImageData(0, 0, w, h).data);
  }, [w, h]);
}

/** 두 RGBA 배열의 평균 절대 차이(0~255)와, 한 채널이라도 tol보다 다른 픽셀 비율 */
export function diff(a, b, tol = 16) {
  let sum = 0, bad = 0;
  for (let i = 0; i < a.length; i += 4) {
    let m = 0;
    for (let k = 0; k < 3; k++) {const d = Math.abs(a[i + k] - b[i + k]); sum += d; if (d > m) m = d;}
    if (m > tol) bad++;
  }
  const n = a.length / 4;
  return {mean: sum / (n * 3), badRatio: bad / n};
}

/** 거의 한 색이면(안 그려졌으면) 작다 */
export function variance(px) {
  let s = 0, s2 = 0, n = 0;
  for (let i = 0; i < px.length; i += 4) {const l = (px[i] + px[i + 1] + px[i + 2]) / 3; s += l; s2 += l * l; n++;}
  return s2 / n - (s / n) ** 2;
}

export const expectNoErrors = errors => expect(errors.filter(e => !/favicon/.test(e))).toEqual([]);
