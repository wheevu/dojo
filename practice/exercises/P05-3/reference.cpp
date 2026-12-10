#include <iostream>
#include <iterator>
#include <list>
#include <unordered_map>

class LRU {
 public:
  explicit LRU(int capacity) : capacity_(capacity) {}
  int get(int key) {
    auto found = index_.find(key);
    if (found == index_.end()) return -1;
    items_.splice(items_.begin(), items_, found->second);
    return found->second->second;
  }
  void put(int key, int value) {
    auto found = index_.find(key);
    if (found != index_.end()) {
      found->second->second = value;
      items_.splice(items_.begin(), items_, found->second);
      return;
    }
    if (static_cast<int>(items_.size()) == capacity_) {
      auto last = std::prev(items_.end());
      index_.erase(last->first);
      items_.pop_back();
    }
    items_.emplace_front(key, value);
    index_[key] = items_.begin();
  }
  void erase(int key) {
    auto found = index_.find(key);
    if (found == index_.end()) return;
    items_.erase(found->second);
    index_.erase(found);
  }
 private:
  int capacity_;
  std::list<std::pair<int, int>> items_;
  std::unordered_map<int, std::list<std::pair<int, int>>::iterator> index_;
};

int main() {
  LRU cache(2);
  cache.put(1, 1);
  cache.put(2, 2);
  cache.erase(1);
  cache.put(3, 3);
  std::cout << cache.get(2) << "\n";
  std::cout << cache.get(1) << "\n";
  std::cout << cache.get(3) << "\n";
}