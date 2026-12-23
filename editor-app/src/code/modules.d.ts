declare module 'virtual:text/*' {
  const text: string;
  export default text;
}
declare module 'monaco-editor/editor/editor.main.js' {
  export * from 'monaco-editor';
}
