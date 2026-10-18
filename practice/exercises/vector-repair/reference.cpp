#include <iostream>
#include <vector>

int main() {
  std::vector<int> values{10, 20};
  const int first = values[0];
  values.push_back(30);
  std::cout << first << '\n';
  std::cout << values.back() << '\n';
}
