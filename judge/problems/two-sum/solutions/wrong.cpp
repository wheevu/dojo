// wrong.cpp - deliberately off by one: reports the complement's index plus one.
// The expected output of tests/001.in is "0 1"; this returns {0, 2}.

#include <unordered_map>
#include <vector>

class Solution {
public:
    std::vector<int> twoSum(std::vector<int>& nums, int target) {
        std::unordered_map<int, int> seen;
        for (int i = 0; i < static_cast<int>(nums.size()); ++i) {
            const auto it = seen.find(target - nums[i]);
            if (it != seen.end()) {
                return {it->second, i + 1};
            }
            seen[nums[i]] = i;
        }
        return {};
    }
};
