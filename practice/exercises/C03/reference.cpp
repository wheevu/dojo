#include <cstdio>
#include <iostream>

struct File {
  std::FILE* handle;
  explicit File(const char* path) : handle(std::fopen(path, "w")) {}
  ~File() {
    if (handle) {
      std::fclose(handle);
      std::cout << "close\n";
    }
  }
  void write(const char* text) { std::fputs(text, handle); }
};

int main() {
  File out{"note.txt"};
  out.write("hello");
  std::cout << "done\n";
}