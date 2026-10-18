// diff.h - stdout comparison for the dojo judge.
//
// Tolerance: trailing whitespace on each line and trailing blank lines are
// ignored; every other difference is a mismatch and the first one is reported.
#pragma once

#include <string>

namespace judge {

struct DiffResult {
    bool equal = true;
    int line = 0;  // 1-based line of the first difference
    bool expectedPresent = true;
    bool actualPresent = true;
    std::string expectedLine;
    std::string actualLine;
    std::string note;  // one-line human summary, empty when equal
};

DiffResult diffOutput(const std::string& expected, const std::string& actual);

}  // namespace judge
