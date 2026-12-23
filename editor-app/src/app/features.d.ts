/** 빌드(features.mjs)가 찾은 기능들: src/features/<이름>/index.ts와 engine/plugins/<이름>/editor/index.ts */
declare module 'virtual:features' {
  const features: import('../api/feature.js').EditorFeature[];
  export default features;
}
