// 큰 월드 좌표: 셀(정수) + 셀 안 위치(실수). 렌더는 카메라 근처를 원점으로 옮긴 좌표로 한다.
// float32(GPU)는 원점에서 수 km만 멀어져도 cm 단위가 흔들린다. 그래서 원점을 카메라를 따라 옮기고
// 씬의 뿌리 객체들을 반대로 민다(floating origin). 게임 로직은 world 좌표(float64)를 쓴다.

export const CELL_SIZE = 256;

export interface CellPos {cx: number; cz: number; x: number; z: number}

/** world(float64) → 셀 좌표 */
export function toCell(wx: number, wz: number, size = CELL_SIZE): CellPos {
  const cx = Math.floor(wx / size), cz = Math.floor(wz / size);
  return {cx, cz, x: wx - cx * size, z: wz - cz * size};
}

/** 셀 좌표 → world */
export const fromCell = (p: CellPos, size = CELL_SIZE) => ({x: p.cx * size + p.x, z: p.cz * size + p.z});

/** 셀 열쇠(문자열). 셀 장면 JSON 파일 이름과 맵 열쇠에 쓴다. */
export const cellKey = (cx: number, cz: number) => `${cx},${cz}`;

/** 원점 이동. 원점은 항상 셀 경계에 둬서 셀 안 좌표가 그대로 렌더 좌표가 되게 한다. */
export class FloatingOrigin {
  /** 렌더 좌표 (0,0)이 가리키는 world 좌표 */
  ox = 0;
  oz = 0;
  shifts = 0;
  private listeners = new Set<(dx: number, dz: number) => void>();

  constructor(public threshold = CELL_SIZE * 4, public cellSize = CELL_SIZE) {}

  toRender(wx: number, wz: number) {return {x: wx - this.ox, z: wz - this.oz};}
  toWorld(rx: number, rz: number) {return {x: rx + this.ox, z: rz + this.oz};}

  /** 원점이 옮겨질 때 (dx, dz)를 받는다. 렌더 좌표에 있는 것들은 (-dx, -dz)만큼 밀어야 한다. */
  onShift(fn: (dx: number, dz: number) => void) {this.listeners.add(fn); return () => this.listeners.delete(fn);}

  /** 카메라의 렌더 좌표를 주면, 원점에서 threshold보다 멀 때 원점을 카메라가 있는 셀로 옮긴다. */
  update(camRx: number, camRz: number): {dx: number; dz: number} | null {
    if (Math.abs(camRx) < this.threshold && Math.abs(camRz) < this.threshold) return null;
    const w = this.toWorld(camRx, camRz);
    const c = toCell(w.x, w.z, this.cellSize);
    const nx = c.cx * this.cellSize, nz = c.cz * this.cellSize;
    const dx = nx - this.ox, dz = nz - this.oz;
    if (!dx && !dz) return null;
    this.ox = nx; this.oz = nz; this.shifts++;
    for (const fn of this.listeners) fn(dx, dz);
    return {dx, dz};
  }

  /** three 씬의 뿌리 객체들을 원점 이동에 맞춰 민다. 돌려준 함수로 끊는다. */
  attachRoots(roots: () => Iterable<{position: {x: number; z: number}}>) {
    return this.onShift((dx, dz) => {for (const o of roots()) {o.position.x -= dx; o.position.z -= dz;}});
  }
}
