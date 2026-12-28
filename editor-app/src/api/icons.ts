// 에디터 아이콘. 16×16 칸의 선 그림(SVG). 이 저장소에서 직접 그렸다(외부 아이콘 묶음을 쓰지 않음).
// 선 굵기 1.5, 끝 둥글게, 색은 글자색(currentColor)을 따른다.
const P: Record<string, string> = {
  play: '<path d="M5 3.5v9l7-4.5z" fill="currentColor" stroke="none"/>',
  stop: '<rect x="4" y="4" width="8" height="8" rx="1" fill="currentColor" stroke="none"/>',
  pause: '<path d="M5.5 3.5v9M10.5 3.5v9"/>',
  step: '<path d="M4 3.5v9l6-4.5z" fill="currentColor" stroke="none"/><path d="M12.5 3.5v9"/>',
  search: '<circle cx="7" cy="7" r="4"/><path d="M10 10l3.5 3.5"/>',
  move: '<path d="M8 1.5v13M1.5 8h13M8 1.5l-2 2M8 1.5l2 2M8 14.5l-2-2M8 14.5l2-2M1.5 8l2-2M1.5 8l2 2M14.5 8l-2-2M14.5 8l-2 2"/>',
  rotate: '<path d="M13 8a5 5 0 1 1-1.5-3.5"/><path d="M11.8 1.8v3h-3"/>',
  scale: '<rect x="2" y="6.5" width="7.5" height="7.5" rx="1"/><path d="M7.5 2h6.5v6.5M14 2l-5.5 5.5"/>',
  world: '<circle cx="8" cy="8" r="6"/><path d="M2 8h12M8 2c2 2 2 10 0 12M8 2c-2 2-2 10 0 12"/>',
  local: '<rect x="3" y="3" width="10" height="10" rx="2"/><path d="M8 5v6M5 8h6"/>',
  pivot: '<circle cx="8" cy="8" r="2"/><circle cx="3" cy="3" r="1"/><circle cx="13" cy="3" r="1"/><circle cx="3" cy="13" r="1"/><circle cx="13" cy="13" r="1"/>',
  each: '<circle cx="4.5" cy="4.5" r="2"/><circle cx="11.5" cy="11.5" r="2"/><path d="M4.5 1.5v6M1.5 4.5h6M11.5 8.5v6M8.5 11.5h6"/>',
  magnet: '<path d="M3.5 2.5v5a4.5 4.5 0 0 0 9 0v-5"/><path d="M3.5 5h3M9.5 5h3M6.5 2.5v5a1.5 1.5 0 0 0 3 0v-5"/>',
  ruler: '<rect x="1.5" y="5" width="13" height="6" rx="1" transform="rotate(-30 8 8)"/><path d="M5 9.5l1-1.7M7.6 8l.8-1.4M10.2 6.5l1-1.7"/>',
  top: '<path d="M2 5.5l6-3 6 3-6 3z"/><path d="M2 9l6 3 6-3"/>',
  eye: '<path d="M1.5 8s2.5-4.5 6.5-4.5S14.5 8 14.5 8 12 12.5 8 12.5 1.5 8 1.5 8z"/><circle cx="8" cy="8" r="2"/>',
  grid: '<rect x="2" y="2" width="12" height="12" rx="1"/><path d="M6 2v12M10 2v12M2 6h12M2 10h12"/>',
  dims: '<path d="M2.5 13.5h11M2.5 11.5v4M13.5 11.5v4M3 3h6v6H3z"/>',
  collider: '<path d="M8 1.8l5.5 3.1v6.2L8 14.2l-5.5-3.1V4.9z" stroke-dasharray="2 1.6"/>',
  vertex: '<path d="M3 12.5L8 3.5l5 9z"/><circle cx="8" cy="3.5" r="1.5" fill="currentColor"/>',
  city: '<path d="M2 14V7l4-2v9M6 14V3.5l5-2V14M11 14V7l3 1.5V14M1 14h14"/>',
  more: '<circle cx="3.5" cy="8" r="1" fill="currentColor"/><circle cx="8" cy="8" r="1" fill="currentColor"/><circle cx="12.5" cy="8" r="1" fill="currentColor"/>',
  lock: '<rect x="3.5" y="7" width="9" height="7" rx="1.5"/><path d="M5.5 7V5a2.5 2.5 0 0 1 5 0v2"/>',
  ai: '<path d="M8 2l1.4 3.6L13 7l-3.6 1.4L8 12l-1.4-3.6L3 7l3.6-1.4z"/>',
  terminal: '<rect x="1.5" y="2.5" width="13" height="11" rx="1.5"/><path d="M4.5 6l2 2-2 2M8.5 10.5h3"/>',
  plus: '<path d="M8 3v10M3 8h10"/>',
  close: '<path d="M4.5 4.5l7 7M11.5 4.5l-7 7"/>',
  chevron: '<path d="M4.5 6.5L8 10l3.5-3.5"/>',
  frame: '<path d="M2 5.5V2h3.5M10.5 2H14v3.5M14 10.5V14h-3.5M5.5 14H2v-3.5"/><rect x="5.5" y="5.5" width="5" height="5" rx="1"/>',
  camera: '<rect x="1.5" y="4.5" width="13" height="9" rx="1.5"/><circle cx="8" cy="9" r="2.5"/><path d="M5.5 4.5l1-2h3l1 2"/>',
  gauge: '<path d="M2.6 12.5a6.3 6.3 0 1 1 10.8 0"/><path d="M8 9.5l3-3.6"/><circle cx="8" cy="9.5" r="1" fill="currentColor"/>',
  pin: '<path d="M8 14.5s4.5-4.2 4.5-7.5a4.5 4.5 0 0 0-9 0c0 3.3 4.5 7.5 4.5 7.5z"/><circle cx="8" cy="7" r="1.5"/>',
};

export type IconName = keyof typeof P;

/** 아이콘 하나를 SVG 요소로 */
export function icon(name: IconName | string, size = 16): SVGSVGElement {
  const ns = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(ns, 'svg');
  svg.setAttribute('viewBox', '0 0 16 16');
  svg.setAttribute('width', String(size));
  svg.setAttribute('height', String(size));
  svg.setAttribute('fill', 'none');
  svg.setAttribute('stroke', 'currentColor');
  svg.setAttribute('stroke-width', '1.5');
  svg.setAttribute('stroke-linecap', 'round');
  svg.setAttribute('stroke-linejoin', 'round');
  svg.setAttribute('aria-hidden', 'true');
  svg.classList.add('pr-icon');
  svg.innerHTML = P[name] ?? '';
  return svg;
}
