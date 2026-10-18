// brute-reference.cpp - O(n^2) reference for the two-sum fixture.
//
// This is a full stdin/stdout program, not a class Solution file: it is the shape
// the later fuzz wave wants for an oracle. Run it with `judge run --direct`.

#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

namespace {

std::vector<int> parseArray(const std::string& line) {
    std::vector<int> values;
    size_t at = line.find('[');
    if (at == std::string::npos) {
        return values;
    }
    std::string digits;
    for (++at; at < line.size(); ++at) {
        const char c = line[at];
        if (c == ']') {
            if (!digits.empty()) {
                values.push_back(std::stoi(digits));
            }
            break;
        }
        if (c == ',' || c == ' ' || c == '\t' || c == '\r') {
            if (!digits.empty()) {
                values.push_back(std::stoi(digits));
                digits.clear();
            }
            continue;
        }
        digits.push_back(c);
    }
    return values;
}

}  // namespace

int main() {
    std::string line;
    if (!std::getline(std::cin, line)) {
        return 1;
    }
    const std::vector<int> nums = parseArray(line);
    if (!std::getline(std::cin, line)) {
        return 1;
    }
    const int target = std::stoi(line);

    for (size_t i = 0; i < nums.size(); ++i) {
        for (size_t j = i + 1; j < nums.size(); ++j) {
            if (nums[i] + nums[j] == target) {
                std::printf("%zu %zu\n", i, j);
                return 0;
            }
        }
    }
    return 1;
}
