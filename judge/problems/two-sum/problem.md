# Two Sum

Given an integer array `nums` and an integer `target`, return the indices `i < j`
such that `nums[i] + nums[j] == target`.

Exactly one answer exists. The same element cannot be used twice.

## Input (stdin)

Two lines:

1. the array as JSON, for example `[2,7,11,15]`
2. the target integer

## Output (stdout)

The two indices in ascending order, space-separated, for example `0 1`.

## Constraints

- `2 <= nums.length <= 10^4`
- `-10^9 <= nums[i], target <= 10^9`
- exactly one valid pair exists

## Interface

The submission is a synced-style file that defines the class and nothing else:

```cpp
class Solution {
public:
    std::vector<int> twoSum(std::vector<int>& nums, int target);
};
```

See `interface.h` for the required includes and `harness.cpp` for how the judge
drives it. Helper data structures are allowed; `main` is not.
