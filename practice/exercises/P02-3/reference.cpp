#include <algorithm>
#include <iostream>
#include <map>
#include <string>
#include <vector>

int main() {
  int k = 0;
  if (!(std::cin >> k)) return 0;
  std::map<std::string, int> counts;
  std::string word;
  while (std::cin >> word) ++counts[word];
  std::vector<std::pair<std::string, int>> ranked(counts.begin(), counts.end());
  std::sort(ranked.begin(), ranked.end(), [](const auto& left, const auto& right) {
    if (left.second != right.second) return left.second > right.second;
    return left.first < right.first;
  });
  if (k > static_cast<int>(ranked.size())) k = static_cast<int>(ranked.size());
  for (int index = 0; index < k; ++index) {
    std::cout << ranked[index].first << " " << ranked[index].second << "\n";
  }
}