// 눈 위 자국: 발자국·바큇자국·끌린 자국의 눌린 정도를 비 가림 지도의 빈 채널(b)에 더한다. 재질의 snow_surface가 읽는다.
// 입력: 정점 location 0 (xy 지도 클립 자리, zw 자국 안 자리: x 나아가는 쪽 -1..1, y 옆 -1.4..1.4), location 1 (x 눌린 정도, y 종류 0 발 1 바퀴 2 몸).
// 출력: location 0 (0, 0, 눌린 정도, 0). 섞기 Add, 깊이 없음. 가장자리에 밀려난 눈은 음수(솟음).

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) uv: vec2<f32>,
  @location(1) look: vec2<f32>,
}

@vertex
fn vs_main(@location(0) at: vec4<f32>, @location(1) look: vec2<f32>) -> VsOut {
  var out: VsOut;
  out.position = vec4<f32>(at.xy, 0.0, 1.0);
  out.uv = at.zw;
  out.look = look;
  return out;
}

// 안쪽이 1, 둘레에 낮은 둑. d는 가장자리까지 (안쪽이 음수, 폭 1 기준)
fn pressed(d: f32) -> f32 {
  let rim = smoothstep(0.0, 0.12, d) * (1.0 - smoothstep(0.12, 0.4, d));
  return smoothstep(0.08, -0.12, d) - 0.18 * rim;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  let p = in.uv;
  var k = 0.0;
  if (in.look.y < 0.5) {
    // 신발 바닥: 앞꿈치와 뒤꿈치 타원, 사이는 조금 좁다
    let toe = length((p - vec2<f32>(0.32, 0.0)) / vec2<f32>(0.62, 0.95)) - 1.0;
    let heel = length((p - vec2<f32>(-0.62, 0.0)) / vec2<f32>(0.36, 0.72)) - 1.0;
    let arch = max(abs(p.x + 0.2) - 0.42, abs(p.y) - 0.6);
    k = pressed(min(min(toe, heel), arch));
  } else {
    k = pressed(abs(p.y) - 0.95);
    if (in.look.y < 1.5 && abs(p.y) < 0.9) { k = k - 0.12 * step(0.5, fract(p.x * 1.5 + abs(p.y) * 0.8)); }  // 바퀴 무늬
  }
  return vec4<f32>(0.0, 0.0, k * in.look.x, 0.0);
}
