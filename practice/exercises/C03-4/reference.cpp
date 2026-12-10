#include <iostream>
#include <string>

struct Text {
  std::string data;
  explicit Text(const char* text) : data(text) {}
};

void show(const Text& text) { std::cout << text.data << "\n"; }

int main() {
  Text text{"hello"};
  show(text);
}