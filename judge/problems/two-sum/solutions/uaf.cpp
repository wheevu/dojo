// uaf.cpp - deliberately reads a freed allocation.
// AddressSanitizer reports a heap-use-after-free and the judge records it.
//
// The read goes through a volatile pointer so the optimizer cannot delete it:
// an unused, non-volatile load after delete() is dead code at -O1.

#include <vector>

class Solution {
public:
    std::vector<int> twoSum(std::vector<int>& nums, int) {
        int* value = new int(nums.empty() ? 0 : nums[0]);
        delete value;
        volatile int* freed = value;
        const int first = *freed;  // use after free, and observable
        (void)first;
        return {0, 0};
    }
};
