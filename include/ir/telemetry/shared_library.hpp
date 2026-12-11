#pragma once

#include <string>

namespace ir {

// RAII wrapper over LoadLibrary/dlopen; Adapter that hides the platform API.
class SharedLibrary {
 public:
  // Returns an unloaded library (loaded() == false) when the file is missing.
  explicit SharedLibrary(const std::string& path);
  ~SharedLibrary();

  SharedLibrary(const SharedLibrary&) = delete;
  SharedLibrary& operator=(const SharedLibrary&) = delete;
  SharedLibrary(SharedLibrary&& other) noexcept;
  SharedLibrary& operator=(SharedLibrary&& other) noexcept;

  [[nodiscard]] bool loaded() const noexcept { return handle_ != nullptr; }
  [[nodiscard]] void* symbol(const char* name) const noexcept;

  template <typename Fn>
  bool resolve(const char* name, Fn& target) const noexcept {
    target = reinterpret_cast<Fn>(symbol(name));
    return target != nullptr;
  }

 private:
  void* handle_ = nullptr;
};

}  // namespace ir
