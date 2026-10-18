// interface.h - the two-sum interface contract.
//
// A submission is a synced-style file that defines exactly this class:
//
//   class Solution {
//   public:
//       std::vector<int> twoSum(std::vector<int>& nums, int target);
//   };
//
// The class is deliberately not declared here: the judge compiles the
// submission through harness.cpp, which includes this header and then the
// submission as one translation unit, so a declaration here plus the
// submission's definition would be a redefinition.
//
// harness.cpp checks the signature at compile time and the verdict reports any
// mismatch as a compile error.

#pragma once

#include <vector>

// Convenience includes for submissions that use them without their own includes,
// which is common in synced NeetCode files.
#include <algorithm>
#include <unordered_map>
