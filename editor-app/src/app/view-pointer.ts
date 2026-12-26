// 3D 뷰에서 오른쪽 버튼으로 둘러보는 동안 마우스를 그 자리에 잡아 둔다 (Pointer Lock). 네이티브·WASM 엔진이 같이 쓴다.
// 누르자마자 잡지 않는다: 짧은 오른쪽 클릭은 메뉴이고, 엔진도 4픽셀을 넘게 끌어야 둘러보기로 친다.
// 잡지 못하면(브라우저가 거절) 예전처럼 마우스가 움직이며 둘러본다.
// 게임이 도는 동안(allowed가 거짓)은 게임이 마우스를 가두고 풀므로 손대지 않는다.
const START_PX = 5;

export function holdPointerWhileLooking(canvas: HTMLCanvasElement, allowed: () => boolean = () => true): void {
  const doc = canvas.ownerDocument;
  let from: {x: number; y: number} | null = null;  // 오른쪽 버튼을 누른 자리 (잠그고 나면 null)
  let looking = false;
  let ours = false;  // 여기서 잠갔다
  const release = () => {
    from = null;
    looking = false;
    if (ours && doc.pointerLockElement === canvas) doc.exitPointerLock();
  };
  canvas.addEventListener('pointerdown', (e) => {
    if (e.button !== 2 || !allowed() || doc.pointerLockElement) return;
    from = {x: e.clientX, y: e.clientY};
    looking = true;
  });
  canvas.addEventListener('pointermove', (e) => {
    if (!from || Math.hypot(e.clientX - from.x, e.clientY - from.y) <= START_PX) return;
    from = null;
    ours = true;
    // 옛 브라우저는 약속을 돌려주지 않는다
    void Promise.resolve(canvas.requestPointerLock() as Promise<void> | undefined).catch(() => {ours = false;});
  });
  // 잠기기 전에 손을 뗐으면 바로 푼다
  doc.addEventListener('pointerlockchange', () => {
    if (doc.pointerLockElement !== canvas) ours = false;
    else if (ours && !looking) release();
  });
  // 다른 버튼을 누른 채 오른쪽만 떼면 pointerup이 아니라 pointermove가 오므로 mouseup으로 본다
  doc.addEventListener('mouseup', (e) => {if (e.button === 2) release();}, true);
  doc.defaultView?.addEventListener('blur', release);
}
