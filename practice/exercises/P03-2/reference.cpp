#include <iostream>
#include <vector>

class BoundedQueue {
 public:
  explicit BoundedQueue(int capacity) : data_(capacity), capacity_(capacity) {}
  bool push(int value) {
    if (capacity_ == 0) return false;
    if (size_ == capacity_) {
      int discarded = 0;
      pop(discarded);
      ++dropped_;
    }
    data_[tail_] = value;
    tail_ = (tail_ + 1) % capacity_;
    ++size_;
    return true;
  }
  bool pop(int& value) {
    if (size_ == 0) return false;
    value = data_[head_];
    head_ = (head_ + 1) % capacity_;
    --size_;
    return true;
  }
  int dropped() const { return dropped_; }
 private:
  std::vector<int> data_;
  int capacity_;
  int head_ = 0;
  int tail_ = 0;
  int size_ = 0;
  int dropped_ = 0;
};

int main() {
  BoundedQueue queue(3);
  queue.push(1);
  queue.push(2);
  queue.push(3);
  queue.push(4);
  std::cout << queue.dropped() << "\n";
  int value = 0;
  while (queue.pop(value)) std::cout << value << " ";
  std::cout << "\n";
}