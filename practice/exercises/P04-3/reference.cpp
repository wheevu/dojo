#include <iostream>
#include <string>

int main() {
  std::string line;
  while (std::getline(std::cin, line)) {
    const std::size_t equals = line.find('=');
    if (equals == std::string::npos || equals == 0 || equals + 1 == line.size()) {
      std::cout << "bad " << line << "\n";
    } else {
      std::cout << "ok " << line.substr(0, equals) << " " << line.substr(equals + 1) << "\n";
    }
  }
}