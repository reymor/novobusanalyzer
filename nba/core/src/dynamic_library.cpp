#include "nba/platform/dynamic_library.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace nba::platform {

DynamicLibrary::DynamicLibrary(std::string path)
    : path_(std::move(path)) {}

DynamicLibrary::~DynamicLibrary() {
  if (handle_ != nullptr) {
#if defined(_WIN32)
    FreeLibrary(static_cast<HMODULE>(handle_));
#else
    dlclose(handle_);
#endif
    handle_ = nullptr;
  }
}

std::unique_ptr<DynamicLibrary> DynamicLibrary::open(const std::string& path,
                                                     std::string* error) {
  std::unique_ptr<DynamicLibrary> library(new DynamicLibrary(path));

#if defined(_WIN32)
  HMODULE handle = LoadLibraryA(path.c_str());
  if (handle == nullptr) {
    library->error_ = "LoadLibrary failed for: " + path;
  } else {
    library->handle_ = static_cast<void*>(handle);
  }
#else
  void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (handle == nullptr) {
    const char* message = dlerror();
    library->error_ = message != nullptr ? message : "dlopen failed";
  } else {
    library->handle_ = handle;
  }
#endif

  if (!library->isOpen()) {
    if (error != nullptr) {
      *error = library->error_;
    }
    return nullptr;
  }

  return library;
}

void* DynamicLibrary::symbol(const std::string& name) const {
  if (handle_ == nullptr) {
    error_ = "library is not open";
    return nullptr;
  }

#if defined(_WIN32)
  void* address =
      reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle_),
                                             name.c_str()));
#else
  // Clear any stale error before dlsym so a null result is meaningful.
  dlerror();
  void* address = dlsym(handle_, name.c_str());
  if (address == nullptr) {
    const char* message = dlerror();
    error_ = message != nullptr ? message : "symbol not found: " + name;
  }
#endif

  return address;
}

}  // namespace nba::platform
