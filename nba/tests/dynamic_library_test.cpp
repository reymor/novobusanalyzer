// Verify the portable dynamic-library wrapper against the C library.

#include <iostream>
#include <string>

#include "nba/platform/dynamic_library.h"

int main() {
#if defined(__linux__)
  std::string error;
  auto library = nba::platform::DynamicLibrary::open("libc.so.6", &error);
  if (!library) {
    std::cerr << "open failed: " << error << '\n';
    return 1;
  }
  if (library->symbol("malloc") == nullptr) {
    std::cerr << "malloc not found: " << library->lastError() << '\n';
    return 1;
  }
  if (library->symbol("nba_symbol_that_does_not_exist_12345") != nullptr) {
    std::cerr << "unexpected symbol lookup result\n";
    return 1;
  }
#else
  std::cout << "dynamic library test skipped on this platform\n";
#endif
  return 0;
}
