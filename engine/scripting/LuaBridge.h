#pragma once
// FM Engine — Lua scripting bridge.
//
// Mirrors the Lua-scripting pattern used by Carimbo (willtobyte/carimbo,
// MIT — "scriptable in Lua", ECS + Wasm web portability) and Defold
// (Apache-2.0 — Lua scripting). Carimbo demonstrates that a Lua binding
// can drive an ECS engine and still port to WebAssembly.
//
// FM Engine adaptation:
//   - Opt-in: build with -DFM_ENABLE_LUA and link Lua (CMake
//     find_package(Lua)). Without it, the bridge reports unavailable and
//     all calls fail safely — the engine builds and tests without Lua.
//   - When available, the bridge opens a lua_State, registers an `fm`
//     global table exposing engine entry points, and can run script files
//     or snippets.

#include <memory>
#include <string>

#if defined(FM_ENABLE_LUA)
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
#endif

namespace fm {

class LuaBridge {
public:
    static LuaBridge& instance() {
        static LuaBridge inst;
        return inst;
    }

    // True when this build has Lua compiled in (Carimbo/Defold pattern:
    // scripting is available when the engine was built with it).
    static bool isAvailable() {
#if defined(FM_ENABLE_LUA)
        return true;
#else
        return false;
#endif
    }

    // Opens the Lua state and registers the engine entry points. Returns
    // false (with p_error filled) when Lua is unavailable or the state
    // could not be created.
    bool open(std::string* p_error = nullptr) {
#if defined(FM_ENABLE_LUA)
        if (state_) return true;
        state_ = luaL_newstate();
        if (!state_) {
            if (p_error) *p_error = "Failed to create lua_State.";
            return false;
        }
        luaL_openlibs(state_);
        registerEngineApi();
        return true;
#else
        if (p_error) *p_error = "Lua not compiled in (build with -DFM_ENABLE_LUA).";
        return false;
#endif
    }

    bool isOpen() const {
#if defined(FM_ENABLE_LUA)
        return state_ != nullptr;
#else
        return false;
#endif
    }

    // Runs a Lua snippet. Returns false and fills p_error on failure.
    bool run(const std::string& p_code, std::string* p_error = nullptr) {
#if defined(FM_ENABLE_LUA)
        if (!state_) {
            if (p_error) *p_error = "Lua state not open.";
            return false;
        }
        if (luaL_dostring(state_, p_code.c_str()) != LUA_OK) {
            if (p_error) *p_error = lua_tostring(state_, -1);
            lua_pop(state_, 1);
            return false;
        }
        return true;
#else
        if (p_error) *p_error = "Lua not compiled in (build with -DFM_ENABLE_LUA).";
        return false;
#endif
    }

    // Runs a Lua script file. Returns false and fills p_error on failure.
    bool runFile(const std::string& p_path, std::string* p_error = nullptr) {
#if defined(FM_ENABLE_LUA)
        if (!state_) {
            if (p_error) *p_error = "Lua state not open.";
            return false;
        }
        if (luaL_dofile(state_, p_path.c_str()) != LUA_OK) {
            if (p_error) *p_error = lua_tostring(state_, -1);
            lua_pop(state_, 1);
            return false;
        }
        return true;
#else
        if (p_error) *p_error = "Lua not compiled in (build with -DFM_ENABLE_LUA).";
        return false;
#endif
    }

    // The underlying lua_State, or nullptr in stub mode / when closed.
    void* state() {
#if defined(FM_ENABLE_LUA)
        return state_;
#else
        return nullptr;
#endif
    }

    void close() {
#if defined(FM_ENABLE_LUA)
        if (state_) {
            lua_close(state_);
            state_ = nullptr;
        }
#endif
    }

private:
    LuaBridge() = default;
    ~LuaBridge() { close(); }

#if defined(FM_ENABLE_LUA)
    // Registers the `fm` global table with engine entry points.
    void registerEngineApi() {
        lua_newtable(state_);
        // fm.version — returns the engine version string.
        lua_pushstring(state_, "FM Engine");
        lua_setfield(state_, -2, "version");
        // fm.log(message) — forwards to the engine logger (stdout).
        lua_pushcfunction(state_, &LuaBridge::luaLog);
        lua_setfield(state_, -2, "log");
        lua_setglobal(state_, "fm");
    }

    static int luaLog(lua_State* p_state) {
        const char* msg = lua_tostring(p_state, 1);
        if (msg) {
            std::printf("[Lua] %s\n", msg);
        }
        return 0;
    }

    lua_State* state_ = nullptr;
#endif
};

} // namespace fm
