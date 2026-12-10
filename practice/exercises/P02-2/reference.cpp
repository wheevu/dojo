#include <cctype>
#include <iostream>
#include <map>
#include <string>

int main() {
  std::map<std::string, int> counts;
  std::string word;
  char ch = 0;
  while (std::cin.get(ch)) {
    if (std::isalpha(static_cast<unsigned char>(ch))) {
      word += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    } else if (!word.empty()) {
      ++counts[word];
      word.clear();
    }
  }
  if (!word.empty()) ++counts[word];
  for (const auto& [word, count] : counts) {
    std::cout << word << " " << count << "\n";
  }
}