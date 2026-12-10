#include <iostream>
#include <map>
#include <string>

int main() {
  std::map<std::string, int> counts;
  std::string word;
  while (std::cin >> word) ++counts[word];
  for (const auto& [word, count] : counts) {
    std::cout << word << " " << count << "\n";
  }
}