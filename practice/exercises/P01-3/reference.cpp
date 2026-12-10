#include <iostream>
#include <string>

int main() {
  int n = 0;
  if (!(std::cin >> n)) return 0;
  for (int value = 1; value <= n; ++value) {
    std::string word;
    if (value % 3 == 0) word += "Fizz";
    if (value % 5 == 0) word += "Buzz";
    if (value % 7 == 0) word += "Bazz";
    if (word.empty()) word = std::to_string(value);
    std::cout << word << "\n";
  }
}