#include <cctype>
#include <iostream>

int main() {
  long long lines = 0, words = 0, characters = 0;
  bool in_word = false;
  char ch = 0;
  while (std::cin.get(ch)) {
    ++characters;
    if (ch == '\n') ++lines;
    if (std::isspace(static_cast<unsigned char>(ch))) {
      in_word = false;
    } else if (!in_word) {
      in_word = true;
      ++words;
    }
  }
  std::cout << lines << " " << words << " " << characters << "\n";
}