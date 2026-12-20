// prism.d.ts 타입 검사용 예 (빌드에 넣지 않는다). tools/typecheck.mjs가 확인한다.
export {};  // prism.d.ts는 같은 폴더라 함께 검사된다(tsconfig include)
const off = prism.on('state', (s) => console.log(s.score));
off();
prism.on('frame', (f) => f.fps.toFixed(0));
void prism.call('viewer.camera.reset').then((r) => r);
void prism.call('ui.state.set', {key: 'score', value: 1});
// @ts-expect-error 없는 명령은 타입 오류
void prism.call('no.such.command');
