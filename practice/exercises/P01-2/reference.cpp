#include <iostream>

int main() {
  int n = 0;
  if (!(std::cin >> n)) return 0;
  for (int value = 1; value <= n; ++value) {
    if (value % 6 == 0) std::cout << "AlphaBeta\n";
    else if (value % 2 == 0) std::cout << "Alpha\n";
    else if (value % 3 == 0) std::cout << "Beta\n";
    else std::cout << value << "\n";
  }
}