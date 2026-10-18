#include "diff.h"

#include <algorithm>
#include <vector>

namespace judge {
namespace {

std::string rstrip(const std::string& line) {
    size_t end = line.size();
    while (end > 0) {
        const char c = line[end - 1];
        if (c == ' ' || c == '\t' || c == '\r') {
            --end;
        } else {
            break;
        }
    }
    return line.substr(0, end);
}

// Split on '\n', strip trailing whitespace per line, and drop trailing blank
// lines (a file ending in "\n" or "\n\n\n" normalizes to the same lines).
std::vector<std::string> normalizedLines(const std::string& text) {
    std::vector<std::string> lines;
    std::string current;
    for (const char c : text) {
        if (c == '\n') {
            lines.push_back(rstrip(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) {
        lines.push_back(rstrip(current));
    }
    while (!lines.empty() && lines.back().empty()) {
        lines.pop_back();
    }
    return lines;
}

std::string quoted(const std::string& value, bool present) {
    if (!present) {
        return "<no line>";
    }
    return "\"" + value + "\"";
}

}  // namespace

DiffResult diffOutput(const std::string& expected, const std::string& actual) {
    const std::vector<std::string> want = normalizedLines(expected);
    const std::vector<std::string> got = normalizedLines(actual);

    const size_t shared = std::min(want.size(), got.size());
    for (size_t i = 0; i < shared; ++i) {
        if (want[i] != got[i]) {
            DiffResult result;
            result.equal = false;
            result.line = static_cast<int>(i) + 1;
            result.expectedLine = want[i];
            result.actualLine = got[i];
            result.note = "mismatch at line " + std::to_string(result.line) + ": expected " +
                          quoted(result.expectedLine, true) + ", got " + quoted(result.actualLine, true);
            return result;
        }
    }

    if (want.size() != got.size()) {
        DiffResult result;
        result.equal = false;
        result.line = static_cast<int>(shared) + 1;
        result.expectedPresent = shared < want.size();
        result.actualPresent = shared < got.size();
        if (result.expectedPresent) {
            result.expectedLine = want[shared];
        }
        if (result.actualPresent) {
            result.actualLine = got[shared];
        }
        result.note = "mismatch at line " + std::to_string(result.line) + ": expected " +
                      quoted(result.expectedLine, result.expectedPresent) + ", got " +
                      quoted(result.actualLine, result.actualPresent) + " (expected " +
                      std::to_string(want.size()) + " line(s), got " + std::to_string(got.size()) + ")";
        return result;
    }

    return DiffResult{};
}

}  // namespace judge
