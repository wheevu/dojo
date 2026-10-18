// infinite.cpp - deliberately non-terminating.
// The volatile counter keeps the loop observable, so -O2 cannot delete it and
// the judge has a real hang to kill.

#include <vector>

namespace {
volatile unsigned long long spin = 0;
}

class Solution {
public:
    std::vector<int> twoSum(std::vector<int>&, int) {
        while (true) {
            spin += 1;
        }
        return {};
    }
};
