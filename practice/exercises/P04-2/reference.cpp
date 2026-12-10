#include <iostream>
#include <string>
#include <vector>

class LineBuffer {
 public:
  std::vector<std::string> feed(const std::string& chunk) {
    buffer_ += chunk;
    std::vector<std::string> lines;
    std::size_t position = 0;
    while ((position = buffer_.find('\n')) != std::string::npos) {
      lines.push_back(buffer_.substr(0, position));
      buffer_.erase(0, position + 1);
    }
    return lines;
  }
  std::string flush() {
    std::string remainder = buffer_;
    buffer_.clear();
    return remainder;
  }
 private:
  std::string buffer_;
};

int main() {
  LineBuffer buffer;
  for (const char* chunk : {"hel", "lo\nwor", "ld\n", "tail"}) {
    for (const auto& line : buffer.feed(chunk)) std::cout << "line " << line << "\n";
  }
  std::cout << "tail " << buffer.flush() << "\n";
}