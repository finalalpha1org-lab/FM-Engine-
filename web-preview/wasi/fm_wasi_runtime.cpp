// ============================================================================
// FM Engine — WASI runtime support for the zig/clang wasm32-wasi build.
//
// wasi-libc++ ships without C++ exception support. The engine is built
// with exceptions "on" in the source sense (a few headers throw on
// programmer errors), so the link needs the two ABI entry points. Like
// Emscripten's default (exceptions disabled) mode, a throw is fatal: the
// message goes to stderr — which the web loader shows in the Output
// panel — and the module traps. Nothing is silently swallowed.
//
// Emscripten builds do not compile this file.
// ============================================================================
#if defined(__wasi__)
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <typeinfo>

extern "C" {
void* __cxa_allocate_exception(std::size_t size) noexcept {
    void* p = std::malloc(size);
    if (!p) __builtin_trap();
    return p;
}
void __cxa_free_exception(void* p) noexcept { std::free(p); }

[[noreturn]] void __cxa_throw(void* obj, std::type_info* type, void (*)(void*)) {
    const char* what = nullptr;
    // Every engine throw uses a std::exception subclass; report what().
    if (type && obj) {
        const std::exception* e = static_cast<const std::exception*>(obj);
        what = e->what();
    }
    std::fprintf(stderr, "[FM Wasm] fatal C++ exception%s%s%s%s\n", type ? " " : "",
                 type ? type->name() : "", what ? ": " : "", what ? what : "");
    std::fflush(stderr);
    __builtin_trap();
}
}
#endif
