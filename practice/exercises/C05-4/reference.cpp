#include <iostream>
#include <vector>

int main() {
  std::vector<int> values;
  values.reserve(2);
  values.push_back(1);
  values.push_back(2);
  const int first = values[0];
  values.push_back(3);
  std::cout << first << "\n";
  std::cout << values.size() << "\n";
}