// harness.cpp - two-sum driver.
//
// The judge compiles this file alone, with -DSOLUTION_FILE='"<absolute>"', so the
// submission only has to define class Solution; stdin/stdout plumbing lives here.

#include "interface.h"

// Synced NeetCode submissions are written against the platform's implicit
// using-directive: `vector<int>` and `unordered_map<int,int>` are common.
using namespace std;

#include SOLUTION_FILE

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// Fail with a readable compile error when the submission is missing twoSum or
// returns the wrong type, instead of a confusing error inside main.
template <typename T, typename = void>
struct has_two_sum : std::false_type {};

template <typename T>
struct has_two_sum<T,
                   std::enable_if_t<std::is_same<decltype(std::declval<T&>().twoSum(
                                                    std::declval<std::vector<int>&>(), std::declval<int>())),
                                                std::vector<int>>::value>> : std::true_type {};

static_assert(has_two_sum<Solution>::value,
              "the submission must define std::vector<int> twoSum(std::vector<int>& nums, int target)");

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
    std::vector<int> nums = parseArray(line);
    if (!std::getline(std::cin, line)) {
        return 1;
    }
    const int target = std::stoi(line);

    Solution solution;
    std::vector<int> answer = solution.twoSum(nums, target);

    if (answer.size() != 2) {
        std::printf("<invalid: twoSum returned %zu element(s)>\n", answer.size());
        return 0;
    }
    const int first = std::min(answer[0], answer[1]);
    const int second = std::max(answer[0], answer[1]);
    std::printf("%d %d\n", first, second);
    return 0;
}
