// 새 스크립트의 처음 글. TS로 적고, 아래 stripped가 타입을 지워 같은 줄의 JS를 만든다(TS 변환기는 에디터에만 있다).
#pragma once

#include <string>
#include <string_view>

namespace prism::script {

struct Template {
  const char* name;
  const char* text;
};

inline constexpr Template kTemplates[] = {
    {"empty", R"TS(// 노드에 붙는 스크립트. 게임을 시작하면 노드마다 하나씩 만들어진다.
// values는 인스펙터에서 노드마다 바꿀 수 있는 값이다.
export const values = {speed: 1};

export default class extends Script {
  start() {
  }

  // 화면을 그릴 때마다
  update(dt: number) {
  }

  // 물리와 같이 1초에 60번
  fixedUpdate(dt: number) {
  }

  // 다른 몸체에 닿기 시작할 때 (땅이나 건물이면 other가 null)
  onContact(other: GameNode | null, contact: Contact) {
  }
}
)TS"},
    {"third-person", R"TS(// 3인칭 캐릭터: WASD·왼쪽 스틱으로 걷고, Shift로 뛰고, Space로 점프, 마우스·오른쪽 스틱으로 둘러본다.
export const values = {speed: 3.5, run: 6.5, jump: 5.5, height: 1.75, radius: 0.35, cameraDistance: 4.5};

export default class extends Script {
  start() {
    const v = this.values;
    this.body = this.node.character({height: v.height, radius: v.radius});
    input.mouse.lock();
  }

  update(dt: number) {
    const v = this.values;
    const heading = this.body.walk({speed: v.speed, run: v.run, jump: v.jump});
    if (heading !== null) {  // 가는 쪽으로 천천히 돌아선다
      const now = this.node.rotation.y;
      const turn = ((heading - now + 540) % 360 + 360) % 360 - 180;
      this.node.rotation = [0, now + turn * Math.min(1, dt * 12), 0];
    }
    camera.thirdPerson(this.body, {distance: v.cameraDistance, height: v.height * 0.85});
  }

  body!: Character;
}
)TS"},
    {"first-person", R"TS(// 1인칭 캐릭터: WASD·왼쪽 스틱으로 걷고, Shift로 뛰고, Space로 점프, 마우스·오른쪽 스틱으로 둘러본다.
export const values = {speed: 3.5, run: 6.5, jump: 5, height: 1.75, radius: 0.35};

export default class extends Script {
  start() {
    const v = this.values;
    this.body = this.node.character({height: v.height, radius: v.radius});
    this.node.visible = false;  // 내 몸이 눈앞을 가리지 않게
    input.mouse.lock();
  }

  update(dt: number) {
    const v = this.values;
    camera.firstPerson(this.body, {height: v.height * 0.92});
    this.body.walk({speed: v.speed, run: v.run, jump: v.jump});
  }

  body!: Character;
}
)TS"},
    {"collect", R"TS(// 모으는 물건: 돌다가 플레이어(캐릭터)가 닿으면 사라지고 2D 화면 값 score가 오른다.
// 노드의 몸체(collider)를 "트리거"로 켜 두면 부딪히지 않고 닿은 것만 안다.
export const values = {spin: 90, player: 'Player'};

export default class extends Script {
  update(dt: number) {
    this.node.rotation.y += this.values.spin * dt;
  }

  onContact(other: GameNode | null) {
    if (!other || other.name !== this.values.player) return;
    ui.set('score', (ui.get('score') ?? 0) + 1);
    this.node.destroy();
  }
}
)TS"},
    {"platform", R"TS(// 오가는 발판. 노드의 몸체를 "정해진 대로 움직임"(kinematic)으로 두면 위에 선 캐릭터도 같이 간다.
export const values = {move: [0, 0, 4], seconds: 4};

export default class extends Script {
  start() {
    this.from = this.node.position.clone();
  }

  fixedUpdate(dt: number) {
    const t = (1 - Math.cos(game.time / this.values.seconds * Math.PI * 2)) / 2;
    this.node.position = this.from.add(Vec3.from(this.values.move).scale(t));
  }

  from!: Vec3;
}
)TS"},
};

inline const Template* find_template(std::string_view name) {
  for (const Template& t : kTemplates)
    if (name == t.name) return &t;
  return nullptr;
}

// 위 틀에 나오는 타입 표기만 지운다 (줄 수는 그대로)
inline std::string stripped(std::string s) {
  for (const std::string_view type : {": GameNode | null", ": Contact", ": number", "!: Character", "!: Vec3"})
    for (size_t at; (at = s.find(type)) != std::string::npos;) s.erase(at, type.size());
  return s;
}

}  // namespace prism::script
