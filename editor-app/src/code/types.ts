// 코드 칸 하나. monaco가 준비되기 전이나 읽지 못했을 때 쓰는 글 상자(textarea)도 같은 모양이다.
export interface CodeEditor {
  /** 파일을 연다. path는 화면 이름부터(예: hud/app.ts). 확장자로 언어를 정한다 */
  open(path: string, text: string, readOnly: boolean): void;
  value: string;
  focused(): boolean;
  onInput(f: () => void): void;
  onBlur(f: () => void): void;
  /** 같이 있는 다른 파일들(경로 → 글): import를 알아보게 */
  project(files: Record<string, string>): void;
  /** 그 줄로 간다 (1부터) */
  reveal(line: number): void;
  /** 줄에 표시를 단다: 중단점들과 멈춘 줄 (디버거를 쓰는 창만 부른다) */
  marks(points: number[], stopped: number | null): void;
  /** 줄 번호 옆을 누르거나 F9를 누른 줄 (1부터) */
  onMark(f: (line: number) => void): void;
  /** Ctrl+S */
  onSave(f: () => void): void;
  dispose(): void;
}

export interface MonacoModule {
  create(host: HTMLElement): CodeEditor;
  monaco: unknown;
}
