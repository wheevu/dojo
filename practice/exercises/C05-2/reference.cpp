#include <iostream>
#include <vector>

int main() {
  std::vector<int> values{3, 4};
  const int second = values[1];
  values.push_back(5);
  std::cout << second << "\n";
  std::cout << values[1] << "\n";
}