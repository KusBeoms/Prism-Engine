// 하늘 돔: 환경광과 같은 해석적 하늘(sky-model)을 배경으로 그린다. 그래서 반사에 비친 하늘과 보이는 하늘이 같다.
// 카메라를 따라다니는 구를 먼 평면 바로 앞에 그린다. 장면에서 가장 먼저(renderOrder) 그리고 깊이를 읽지도 쓰지도 않아 다른 물체가 모두 위에 덮인다.
// 보이는 밝기는 지평선이 안개색과 같아지도록 맞춘다(멀리 안개에 잠긴 건물과 하늘이 이어진다).
import {three, threeRevision} from '../three-compat.js';
import {SKY_GLSL, skyRadiance, skyUniforms, writeSkyUniforms, type SkyParams} from './sky-model.js';

const VERTEX = /* glsl */ `
varying vec3 vSkyDir;
void main() {
  vSkyDir = position;
  vec4 p = projectionMatrix * vec4(mat3(viewMatrix) * position, 1.0);
  // 깊이를 1 바로 앞에 둔다. 정확히 1이면 GPU에 따라 먼 평면에서 잘려 나간다.
  gl_Position = vec4(p.xy, p.w * 0.99999, p.w);
}
`;

const fragment = (colorspaceChunk: string) => /* glsl */ `
${SKY_GLSL}
uniform float uSkyGain;
varying vec3 vSkyDir;
void main() {
  gl_FragColor = vec4(prismSkyRadiance(normalize(vSkyDir)) * uSkyGain, 1.0);
  #include <tonemapping_fragment>
  #include <${colorspaceChunk}>
}
`;

export interface SkyDome {
  mesh: any;
  update(sky: SkyParams, fogColor?: {r: number; g: number; b: number} | null): void;
  dispose(): void;
}

export function createSkyDome(): SkyDome {
  const T = three();
  const uniforms: Record<string, {value: any}> = {uSkyGain: {value: 1}};
  let ready = false;
  const geometry = new T.SphereGeometry(1, 32, 16);
  const material = new T.ShaderMaterial({
    name: 'PrismSky', uniforms, vertexShader: VERTEX,
    fragmentShader: fragment(threeRevision() >= 154 ? 'colorspace_fragment' : 'encodings_fragment'),
    side: T.BackSide, depthWrite: false, depthTest: false, fog: false,
  });
  material.userData.keep = true;
  const mesh = new T.Mesh(geometry, material);
  mesh.name = 'PrismSkyDome';
  mesh.frustumCulled = false;
  mesh.renderOrder = -1e6;
  mesh.userData.prismSky = true;
  mesh.visible = false;
  return {
    mesh,
    update(sky, fogColor) {
      if (!ready) {Object.assign(uniforms, skyUniforms(T, sky)); ready = true; material.needsUpdate = true;}
      writeSkyUniforms(uniforms, sky);
      const h = skyRadiance({...sky, halo: [0, 0, 0]}, [1, 0, 0]);
      const lum = (c: number[]) => 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
      uniforms.uSkyGain.value = fogColor ? lum([fogColor.r, fogColor.g, fogColor.b]) / Math.max(1e-5, lum(h)) : 1;
      mesh.visible = true;
    },
    dispose() {geometry.dispose(); material.dispose(); mesh.removeFromParent?.();},
  };
}
