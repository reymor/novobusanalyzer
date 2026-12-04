#ifndef NBA_CORE_INCLUDE_NBA_PLATFORM_DYNAMIC_LIBRARY_H_
#define NBA_CORE_INCLUDE_NBA_PLATFORM_DYNAMIC_LIBRARY_H_

#include <memory>
#include <string>

namespace nba::platform {

// Thin, portable wrapper around dlopen/LoadLibrary. Used for plugins and,
// later, for the Windows vendor driver DLLs.
class DynamicLibrary {
 public:
  ~DynamicLibrary();

  DynamicLibrary(const DynamicLibrary&) = delete;
  DynamicLibrary& operator=(const DynamicLibrary&) = delete;

  // Open `path`. Returns null on failure and fills `error` when provided.
  static std::unique_ptr<DynamicLibrary> open(const std::string& path,
                                              std::string* error = nullptr);

  // Resolve a symbol. Returns null when the symbol or the library is missing.
  void* symbol(const std::string& name) const;

  bool isOpen() const { return handle_ != nullptr; }
  const std::string& path() const { return path_; }
  const std::string& lastError() const { return error_; }

 private:
  explicit DynamicLibrary(std::string path);

  void* handle_ = nullptr;
  std::string path_;
  mutable std::string error_;
};

}  // namespace nba::platform

#endif  // NBA_CORE_INCLUDE_NBA_PLATFORM_DYNAMIC_LIBRARY_H_
