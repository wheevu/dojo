#include <iostream>
#include <vector>

class BoundedQueue {
 public:
  explicit BoundedQueue(int capacity) : data_(capacity), capacity_(capacity) {}
  bool push(int value) {
    if (closed_ || size_ == capacity_) return false;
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
  void close() { closed_ = true; }
 private:
  std::vector<int> data_;
  int capacity_;
  int head_ = 0;
  int tail_ = 0;
  int size_ = 0;
  bool closed_ = false;
};

int main() {
  BoundedQueue queue(3);
  queue.push(1);
  queue.push(2);
  queue.close();
  std::cout << queue.push(3) << "\n";
  int value = 0;
  while (queue.pop(value)) std::cout << value << " ";
  std::cout << "\n";
  std::cout << queue.pop(value) << "\n";
}