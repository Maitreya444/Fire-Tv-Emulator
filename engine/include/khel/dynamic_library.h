// dynamic_library.h — RAII wrapper around dlopen/dlsym/dlclose (LoadLibrary on Windows).
//
// The library stays loaded exactly as long as the DynamicLibrary object lives.
// It can be moved but not copied, so there is always exactly one owner.
#pragma once

#include <string>
#include <utility>

namespace khel {

class DynamicLibrary {
public:
    DynamicLibrary() = default;
    ~DynamicLibrary() { close(); }

    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;

    DynamicLibrary(DynamicLibrary&& other) noexcept
        : handle_(std::exchange(other.handle_, nullptr)) {}
    DynamicLibrary& operator=(DynamicLibrary&& other) noexcept {
        if (this != &other) {
            close();
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }

    // Returns false and fills `error` on failure.
    bool open(const std::string& path, std::string& error);

    bool is_open() const noexcept { return handle_ != nullptr; }

    // Looks up a function by name. Returns nullptr if it isn't exported.
    template <typename Fn>
    Fn symbol(const char* name) const noexcept {
        return reinterpret_cast<Fn>(raw_symbol(name));
    }

private:
    void* raw_symbol(const char* name) const noexcept;
    void close() noexcept;

    void* handle_ = nullptr;
};

}  // namespace khel
