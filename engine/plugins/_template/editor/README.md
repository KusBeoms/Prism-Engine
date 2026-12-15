# 에디터에서 보이는 모습

따로 화면 코드를 짜지 않아도 된다. 명령 스키마가 곧 화면이다.

- `title`: 팔레트·메뉴·툴팁 이름
- `x-group`: 팔레트와 도움말의 묶음
- `x-context`: `["node"]`면 노드 오른쪽 클릭 메뉴, `["scene"]`면 빈 곳 메뉴에 나온다
- 각 속성의 `title`, `default`, `minimum`/`maximum`, `enum`: 입력 칸과 검사
- `x-readonly`: 상태를 바꾸지 않음 (기록에 안 남고 AI 읽기 전용 모드에서도 돈다)
- `x-irreversible`: 파일 쓰기처럼 되돌릴 수 없는 일. 실행 전에 묻는다
