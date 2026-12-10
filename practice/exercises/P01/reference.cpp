#include <iostream>

int main() {
  int n = 0;
  if (!(std::cin >> n)) return 0;
  for (int value = 1; value <= n; ++value) {
    if (value % 15 == 0) std::cout << "FizzBuzz\n";
    else if (value % 3 == 0) std::cout << "Fizz\n";
    else if (value % 5 == 0) std::cout << "Buzz\n";
    else std::cout << value << "\n";
  }
}