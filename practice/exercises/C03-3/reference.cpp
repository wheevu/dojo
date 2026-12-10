#include <iostream>
#include <stdexcept>

struct Resource {
  char name;
  explicit Resource(char n) : name(n) { std::cout << "open " << name << "\n"; }
  ~Resource() { std::cout << "close " << name << "\n"; }
};

struct Pair {
  Resource first;
  Resource second;
  Pair() : first{'A'}, second{'B'} {
    throw std::runtime_error("boom");
  }
};

int main() {
  try {
    Pair pair;
  } catch (const std::exception&) {
    std::cout << "caught\n";
  }
}