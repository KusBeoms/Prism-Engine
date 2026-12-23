// 코드 칸 하나. monaco가 준비되기 전이나 읽지 못했을 때 쓰는 글 상자(textarea)도 같은 모양이다.
export interface CodeEditor {
  /** 파일을 연다. path는 화면 이름부터(예: hud/app.ts). 확장자로 언어를 정한다 */
  open(path: string, text: string, readOnly: boolean): void;
  value: string;
  focused(): boolean;
  onInput(f: () => void): void;
  onBlur(f: () => void): void;
  /** Ctrl+S */
  onSave(f: () => void): void;
  dispose(): void;
}

export interface MonacoModule {
  create(host: HTMLElement): CodeEditor;
  monaco: unknown;
}
