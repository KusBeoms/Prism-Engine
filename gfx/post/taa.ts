// 시간 누적 안티에일리어싱(TAA).
// 매 프레임 투영을 화소 아래 크기로 흔들어(Halton 2,3) 그리고, 깊이로 지난 프레임 위치를 되짚어(카메라 재투영)
// 기록 버퍼와 섞는다. 기록은 YCoCg 공간의 이웃 분산 상자로 잘라(variance clipping) 움직이는 물체의 잔상을 줄인다.
// 기록 읽기는 Catmull-Rom 5탭이라 쌍선형보다 덜 흐리다. 밝은 점의 깜빡임은 휘도 가중으로 누른다.
// 지금은 물체별 움직임 벡터가 없다: 움직이는 차는 분산 상자가 잡는다(계획서 5단계에서 움직임 벡터를 더한다).

/** Halton 수열(밑 b)의 i번째 값, 0..1 */
export function halton(i: number, b: number): number {
  let f = 1, r = 0;
  for (let n = i; n > 0; n = Math.floor(n / b)) {f /= b; r += f * (n % b);}
  return r;
}

/** k번째 흔들림(화소 단위, −0.5..0.5). 길이 n의 Halton(2,3) 주기. */
export function taaJitter(k: number, n = 8): [number, number] {
  const i = (k % n) + 1;
  return [halton(i, 2) - 0.5, halton(i, 3) - 0.5];
}

/** 투영 행렬에 흔들림을 더한다(원근·직교 둘 다). 원래 값을 돌려준다. */
export function jitterProjection(m: any, jx: number, jy: number, width: number, height: number): [number, number, number, number] {
  const e = m.elements, saved: [number, number, number, number] = [e[8], e[9], e[12], e[13]];
  const dx = (2 * jx) / width, dy = (2 * jy) / height;
  if (e[15] === 0) {e[8] -= dx; e[9] -= dy;} // 원근: clip.xy += j·w, w = −z 이므로 z 열에서 뺀다
  else {e[12] += dx; e[13] += dy;}           // 직교
  return saved;
}
export function restoreProjection(m: any, s: [number, number, number, number]): void {
  const e = m.elements;
  e[8] = s[0]; e[9] = s[1]; e[12] = s[2]; e[13] = s[3];
}

export const TAA_FRAG = /* glsl */ `
uniform sampler2D current;
uniform sampler2D history;
uniform sampler2D depthTex;
uniform mat4 invViewProj;   // 이번 프레임(흔들림 뺀)
uniform mat4 prevViewProj;  // 지난 프레임(흔들림 뺀)
uniform vec2 texel;
uniform vec2 jitterUv;      // 이번 프레임 흔들림(uv 단위)
uniform float feedback;     // 기록 비중(0.9 정도)
uniform float clipGamma;    // 분산 상자 폭(1 정도)
uniform bool reset;
varying vec2 vUv;

vec3 toYCoCg(vec3 c) { return vec3(dot(c, vec3(0.25, 0.5, 0.25)), dot(c, vec3(0.5, 0.0, -0.5)), dot(c, vec3(-0.25, 0.5, -0.25))); }
vec3 fromYCoCg(vec3 c) { return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }
// 밝은 화소가 평균을 끌고 다니지 않게 휘도로 눌러서 다룬다(Karis 2014).
vec3 compress(vec3 c) { return c / (1.0 + max(c.r, max(c.g, c.b))); }
vec3 expand(vec3 c) { return c / max(1.0 - max(c.r, max(c.g, c.b)), 1e-4); }

vec3 sampleHistory(vec2 uv) {
  // Catmull-Rom 5탭(Jimenez 2016): 모서리 4탭을 버리고 쌍선형 탭으로 묶는다.
  vec2 size = 1.0 / texel;
  vec2 p = uv * size, tc = floor(p - 0.5) + 0.5, f = p - tc;
  vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
  vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
  vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
  vec2 w3 = f * f * (-0.5 + 0.5 * f);
  vec2 w12 = w1 + w2, o12 = w2 / w12;
  vec2 t0 = (tc - 1.0) * texel, t3 = (tc + 2.0) * texel, t12 = (tc + o12) * texel;
  vec3 c = texture2D(history, vec2(t12.x, t0.y)).rgb * (w12.x * w0.y)
         + texture2D(history, vec2(t0.x, t12.y)).rgb * (w0.x * w12.y)
         + texture2D(history, t12).rgb * (w12.x * w12.y)
         + texture2D(history, vec2(t3.x, t12.y)).rgb * (w3.x * w12.y)
         + texture2D(history, vec2(t12.x, t3.y)).rgb * (w12.x * w3.y);
  float w = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
  return max(c / w, vec3(0.0));
}

void main() {
  // 이웃 3×3: 평균·분산(YCoCg, 눌린 값), 그리고 가장 가까운 깊이(물체 가장자리에서 앞 물체를 따른다).
  vec3 m1 = vec3(0.0), m2 = vec3(0.0), center = vec3(0.0);
  float nearest = 1.0; vec2 nearestUv = vUv;
  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
    vec2 uv = vUv + vec2(float(x), float(y)) * texel;
    vec3 c = toYCoCg(compress(texture2D(current, uv).rgb));
    if (x == 0 && y == 0) center = c;
    m1 += c; m2 += c * c;
    float d = texture2D(depthTex, uv).x;
    if (d < nearest) { nearest = d; nearestUv = uv; }
  }
  if (reset) { gl_FragColor = vec4(expand(fromYCoCg(center)), 1.0); return; }
  vec3 mean = m1 / 9.0, sigma = sqrt(max(m2 / 9.0 - mean * mean, vec3(0.0)));
  vec3 lo = mean - clipGamma * sigma, hi = mean + clipGamma * sigma;

  // 재투영: 가장 가까운 깊이의 화소 위치를 월드로 올렸다가 지난 프레임 화면으로 내린다.
  vec4 ndc = vec4((nearestUv - jitterUv) * 2.0 - 1.0, nearest * 2.0 - 1.0, 1.0);
  vec4 world = invViewProj * ndc; world /= world.w;
  vec4 prev = prevViewProj * world;
  vec2 prevUv = prev.xy / prev.w * 0.5 + 0.5 + (vUv - nearestUv);
  if (prev.w <= 0.0 || any(lessThan(prevUv, vec2(0.0))) || any(greaterThan(prevUv, vec2(1.0)))) {
    gl_FragColor = vec4(expand(fromYCoCg(center)), 1.0); return;
  }
  vec3 h = toYCoCg(compress(sampleHistory(prevUv)));
  // 상자 중심 쪽으로 잘라낸다(모서리로 그냥 묶는 것보다 색이 덜 틀어진다).
  vec3 dir = h - mean, ext = max((hi - lo) * 0.5, vec3(1e-5));
  vec3 a = abs(dir / ext);
  float s = max(a.x, max(a.y, a.z));
  if (s > 1.0) h = mean + dir / s;
  // 많이 움직인 화소는 기록 비중을 줄인다(흐림 방지).
  float motion = length((prevUv - vUv) / texel);
  float fb = mix(feedback, feedback * 0.75, clamp(motion / 8.0, 0.0, 1.0));
  vec3 outc = mix(center, h, fb);
  gl_FragColor = vec4(expand(fromYCoCg(outc)), 1.0);
}`;
