// run_viewer_check.mjs가 브라우저에 넣는 묶음의 입구: 에디터의 명령 등록부와 MCP·C++ 다리.
export {CommandRegistry} from '../../../kernel/commands.js';
export {handleBridgeMessage, toolsOf} from '../../../editor/mcp-bridge.js';
export {registerNativeCommands, wasmCommandApi} from '../../../editor/native-bridge.js';
