#include "prism/kernel/bus.hpp"

#include <chrono>
#include <cstring>

namespace prism {

uint32_t Bus::topic(std::string_view name) {
  std::string key(name);
  auto it = ids_.find(key);
  if (it != ids_.end()) return it->second;
  uint32_t id = static_cast<uint32_t>(names_.size());
  ids_.emplace(key, id);
  names_.push_back(std::move(key));
  subs_.emplace_back();
  return id;
}

std::string_view Bus::topic_name(uint32_t id) const {
  return id < names_.size() ? std::string_view(names_[id]) : std::string_view();
}

int Bus::subscribe(uint32_t topic, PrismTopicFn fn, void* user, const void* owner) {
  if (topic == 0 || topic >= subs_.size() || !fn) return -1;
  subs_[topic].push_back({fn, user, owner});
  return 0;
}

void Bus::unsubscribe_owner(const void* owner) {
  if (!owner) return;
  for (auto& list : subs_) std::erase_if(list, [owner](const Sub& s) { return s.owner == owner; });
}

void Bus::publish(uint32_t topic, const void* msg, uint32_t size) {
  if (topic == 0 || topic >= subs_.size()) return;
  uint32_t offset = static_cast<uint32_t>(bytes_.size());
  if (size) {
    bytes_.resize(bytes_.size() + size);
    std::memcpy(bytes_.data() + offset, msg, size);
  }
  queue_.push_back({topic, offset, size});
}

uint32_t Bus::dispatch() {
  // 전달 중 publish가 버퍼를 다시 잡아도 안전하도록 바꿔 끼운 뒤 전달한다.
  delivering_.swap(queue_);
  delivering_bytes_.swap(bytes_);
  queue_.clear();
  bytes_.clear();
  for (const Pending& p : delivering_) {
    const void* msg = p.size ? delivering_bytes_.data() + p.offset : nullptr;
    for (const Sub& s : subs_[p.topic]) {
      const auto t0 = std::chrono::steady_clock::now();
      s.fn(s.user, msg, p.size);
      OwnerTime& t = times_[s.owner];
      t.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      ++t.messages;
    }
  }
  auto n = static_cast<uint32_t>(delivering_.size());
  delivering_.clear();
  delivering_bytes_.clear();
  return n;
}

}  // namespace prism
