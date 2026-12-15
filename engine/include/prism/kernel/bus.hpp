// 메시지 버스: 토픽은 이름이 아니라 id로 찾는다.
// publish는 메시지를 프레임 버퍼에 복사만 하고, dispatch가 쌓인 순서대로 구독자에게 한 번에 전달한다.
// 프레임 버퍼는 지우고 다시 쓰므로, 자리가 잡힌 뒤로는 메시지마다 할당하지 않는다.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "prism/plugin_abi.h"

namespace prism {

class Bus {
public:
  // 같은 이름은 늘 같은 id. 0은 쓰지 않는다.
  uint32_t topic(std::string_view name);
  std::string_view topic_name(uint32_t id) const;

  // owner가 있으면 unsubscribe_owner로 한 번에 뗄 수 있다(플러그인을 끄거나 다시 불러올 때).
  int subscribe(uint32_t topic, PrismTopicFn fn, void* user, const void* owner = nullptr);
  void unsubscribe_owner(const void* owner);
  void publish(uint32_t topic, const void* msg, uint32_t size);
  // 쌓인 메시지를 전달하고 버퍼를 비운다. 전달 중에 publish된 메시지는 다음 dispatch로 간다.
  // 전달한 메시지 수를 돌려준다.
  uint32_t dispatch();
  uint32_t pending() const { return static_cast<uint32_t>(queue_.size()); }
  // 구독자 owner별 전달 CPU 시간(ms)과 전달 수 (reset_times부터). owner가 없으면 nullptr 칸.
  struct OwnerTime {
    double ms = 0;
    uint64_t messages = 0;
  };
  const std::unordered_map<const void*, OwnerTime>& times() const { return times_; }
  void reset_times() { times_.clear(); }

private:
  struct Sub {
    PrismTopicFn fn;
    void* user;
    const void* owner;
  };
  struct Pending {
    uint32_t topic;
    uint32_t offset;
    uint32_t size;
  };
  std::unordered_map<std::string, uint32_t> ids_;
  std::vector<std::string> names_{""};
  std::vector<std::vector<Sub>> subs_{{}};
  std::vector<Pending> queue_, delivering_;
  std::vector<uint8_t> bytes_, delivering_bytes_;
  std::unordered_map<const void*, OwnerTime> times_;
};

}  // namespace prism
