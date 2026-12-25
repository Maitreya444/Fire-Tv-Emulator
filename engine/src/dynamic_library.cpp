#include "khel/dynamic_library.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace khel {

bool DynamicLibrary::open(const std::string& path, std::string& error) {
    close();
#ifdef _WIN32
    handle_ = reinterpret_cast<void*>(::LoadLibraryA(path.c_str()));
    if (!handle_) error = "LoadLibrary failed for " + path;
#else
    // RTLD_LOCAL keeps each core's symbols private, so two cores that both
    // export retro_run don't clash.
    handle_ = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle_) {
        const char* why = ::dlerror();
        error = why ? why : ("dlopen failed for " + path);
    }
#endif
    return handle_ != nullptr;
}

void* DynamicLibrary::raw_symbol(const char* name) const noexcept {
    if (!handle_) return nullptr;
#ifdef _WIN32
    return reinterpret_cast<void*>(::GetProcAddress(static_cast<HMODULE>(handle_), name));
#else
    return ::dlsym(handle_, name);
#endif
}

void DynamicLibrary::close() noexcept {
    if (!handle_) return;
#ifdef _WIN32
    ::FreeLibrary(static_cast<HMODULE>(handle_));
#else
    ::dlclose(handle_);
#endif
    handle_ = nullptr;
}

}  // namespace khel
