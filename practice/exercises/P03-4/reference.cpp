#include <iostream>
#include <vector>

class BoundedQueue {
 public:
  explicit BoundedQueue(int capacity) : data_(capacity), capacity_(capacity) {}
  bool push(int value) {
    if (size_ == capacity_) return false;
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
  int front() const { return data_[head_]; }
  int back() const { return data_[(tail_ + capacity_ - 1) % capacity_]; }
  int size() const { return size_; }
 private:
  std::vector<int> data_;
  int capacity_;
  int head_ = 0;
  int tail_ = 0;
  int size_ = 0;
};

int main() {
  BoundedQueue queue(3);
  queue.push(1);
  queue.push(2);
  queue.push(3);
  int value = 0;
  queue.pop(value);
  queue.push(4);
  std::cout << queue.front() << " " << queue.back() << " " << queue.size() << "\n";
  while (queue.pop(value)) std::cout << value << " ";
  std::cout << "\n";
}