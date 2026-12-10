#include <iostream>

struct Lock {
  void lock() { std::cout << "locked\n"; }
  void unlock() { std::cout << "unlocked\n"; }
};

struct Guard {
  Lock& lock;
  explicit Guard(Lock& value) : lock(value) { lock.lock(); }
  ~Guard() { lock.unlock(); }
};

void work(Lock& lock) {
  Guard guard{lock};
  std::cout << "work\n";
  if (true) return;
}

int main() {
  Lock lock;
  work(lock);
  std::cout << "done\n";
}