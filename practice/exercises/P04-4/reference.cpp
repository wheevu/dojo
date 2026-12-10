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
      const std::string line = buffer_.substr(0, position);
      buffer_.erase(0, position + 1);
      if (line.size() > 8) {
        lines.push_back("too long");
      } else {
        lines.push_back("line " + line);
      }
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
  for (const char* chunk : {"short\nlonger", " than eight\n", "ok\n", "tail"}) {
    for (const auto& line : buffer.feed(chunk)) std::cout << line << "\n";
  }
  std::cout << "tail " << buffer.flush() << "\n";
}