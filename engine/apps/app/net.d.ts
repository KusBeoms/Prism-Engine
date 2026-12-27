/** 온라인 게임의 웹소켓. 돌려준 함수를 프레임마다 부르고, 끝나면 true로 부른다 */
export function prismNet(pump: (args: {in: string[][]}) => unknown): (stop?: boolean) => void;
