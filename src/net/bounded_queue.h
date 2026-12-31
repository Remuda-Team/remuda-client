#pragma once

#include <cstddef>
#include <deque>
#include <iterator>
#include <mutex>
#include <utility>
#include <vector>

namespace remuda {

// A queue between two threads that never grows past `Limit`: the oldest item makes room.
template <typename T, size_t Limit>
class BoundedQueue {
 public:
  void Push(T item) {
    std::lock_guard lock(mutex_);
    if (items_.size() == Limit) items_.pop_front();
    items_.push_back(std::move(item));
  }

  std::vector<T> TakeAll() {
    std::deque<T> taken;
    {
      std::lock_guard lock(mutex_);
      taken.swap(items_);
    }
    return {std::make_move_iterator(taken.begin()), std::make_move_iterator(taken.end())};
  }

 private:
  std::mutex mutex_;
  std::deque<T> items_;
};

}  // namespace remuda
