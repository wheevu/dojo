#include <iostream>

struct Buffer {
  int* data;
  explicit Buffer(int size) : data(new int[size]) { data[0] = 7; }
  ~Buffer() {
    delete[] data;
    std::cout << "free\n";
  }
};

int main() {
  Buffer buffer{4};
  std::cout << "value " << buffer.data[0] << "\n";
  if (buffer.data[0] == 7) {
    std::cout << "early\n";
    return 0;
  }
  std::cout << "late\n";
}