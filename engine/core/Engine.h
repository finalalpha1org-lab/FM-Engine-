#pragma once
// FM Engine — Engine singleton.
//
// Mirrors Godot Engine's engine.cpp (MIT licensed) for the engine-level
// API: frame limits, audio latency, frames-drawn tracking, frame delay,
// version/author/donor/copyright/license info, architecture name, GPU
// debug flags, print toggles, name-based singleton registry, and the
// write-movie / shader-cache paths.
//
// Adaptation notes (FM Engine is not a server-based engine like Godot):
//   - Timing knobs (time scale, physics ticks per second, max physics
//     steps per frame, jitter fix) live on EngineLoop, which applies them
//     per tick. This class is the engine-level singleton for everything
//     that is not loop timing.
//   - The singleton registry stores void* handles instead of Godot's
//     Object* (FM Engine has no single Object base class).
//   - Print toggles are static members instead of Godot's CoreGlobals.

#include "JSON.h"
#include "authors.h"
#include "license.h"
#include "version.h"

#include <cstdint>
#include <iostream>
#include <map>
#include <string>
#include <vector>

// Emscripten/Wasm compatibility: same no-op mutex shims as EngineLoop.h so
// this header compiles cleanly for the single-threaded web build.
#if defined(__EMSCRIPTEN__)
#include <core/WasmCompat.h>
#ifndef FM_MUTEX
#define FM_MUTEX fm::NoOpMutex
#define FM_LOCK_GUARD fm::NoOpLockGuard
#endif
#else
#include <mutex>
#ifndef FM_MUTEX
#define FM_MUTEX std::mutex
#define FM_LOCK_GUARD std::lock_guard
#endif
#endif

namespace fm {

class Engine {
public:
    // A named engine-level singleton. Mirrors Godot's Engine::Singleton:
    // user_created marks singletons registered by user code, editor_only
    // hides them outside the editor.
    struct Singleton {
        std::string name;
        void* ptr;
        std::string class_name;
        bool user_created = false;
        bool editor_only = false;

        Singleton(const std::string& p_name, void* p_ptr,
                  const std::string& p_class_name) :
            name(p_name), ptr(p_ptr), class_name(p_class_name) {}
    };

    // Consecutive unsynced frames before notifyFrameServerSynced() warns.
    // Mirrors Godot's SERVER_SYNC_FRAME_COUNT_WARNING.
    static constexpr int SERVER_SYNC_FRAME_COUNT_WARNING = 4;

    // ---- Singleton pointer ----

    static Engine* getSingleton() { return singleton; }

    Engine() { singleton = this; }

    ~Engine() {
        if (singleton == this) {
            singleton = nullptr;
        }
    }

    // ---- Rendering / frame limits ----

    void setMaxFps(int p_fps) {
        maxFps = p_fps > 0 ? p_fps : 0;
    }

    int getMaxFps() const { return maxFps; }

    // ---- Audio ----

    void setAudioOutputLatency(int p_msec) {
        audioOutputLatency = p_msec > 1 ? p_msec : 1;
    }

    int getAudioOutputLatency() const { return audioOutputLatency; }

    // ---- Frames drawn / server-sync warning ----

    void incrementFramesDrawn() {
        if (frameServerSynced) {
            serverSyncs++;
        } else {
            serverSyncs = 0;
        }
        frameServerSynced = false;
        framesDrawn++;
    }

    uint64_t getFramesDrawn() const { return framesDrawn; }

    // Marks the frame as server-synced; returns true when the frame was not
    // synced for more than SERVER_SYNC_FRAME_COUNT_WARNING consecutive frames.
    bool notifyFrameServerSynced() {
        frameServerSynced = true;
        return serverSyncs > SERVER_SYNC_FRAME_COUNT_WARNING;
    }

    // ---- Frame delay ----

    void setFrameDelay(uint32_t p_msec) { frameDelay = p_msec; }
    uint32_t getFrameDelay() const { return frameDelay; }

    // ---- Version info ----

    JSONValue getVersionInfo() const {
        JSONValue dict;
        dict.set("major", FM_VERSION_MAJOR);
        dict.set("minor", FM_VERSION_MINOR);
        dict.set("patch", FM_VERSION_PATCH);
        dict.set("hex", FM_VERSION_HEX);
        dict.set("status", FM_VERSION_STATUS);
        dict.set("build", FM_VERSION_BUILD);

        std::string hash = FM_VERSION_HASH;
        dict.set("hash", hash.empty() ? std::string("unknown") : hash);
        dict.set("timestamp", FM_VERSION_TIMESTAMP);

        std::string stringver = std::to_string(FM_VERSION_MAJOR) + "." +
                                std::to_string(FM_VERSION_MINOR);
        if (FM_VERSION_PATCH != 0) {
            stringver += "." + std::to_string(FM_VERSION_PATCH);
        }
        stringver += "-" + std::string(FM_VERSION_STATUS) +
                     " (" + std::to_string(FM_VERSION_BUILD) + ")";
        dict.set("string", stringver);

        return dict;
    }

    // ---- Author / donor / copyright / license info ----

    JSONValue getAuthorInfo() const {
        JSONValue dict;
        dict.set("lead_developers", arrayFromInfo(AUTHORS_LEAD_DEVELOPERS));
        dict.set("project_managers", arrayFromInfo(AUTHORS_PROJECT_MANAGERS));
        dict.set("founders", arrayFromInfo(AUTHORS_FOUNDERS));
        dict.set("developers", arrayFromInfo(AUTHORS_DEVELOPERS));
        return dict;
    }

    JSONValue getDonorInfo() const {
        JSONValue donors;
        donors.set("patrons", arrayFromInfo(DONORS_PATRONS));
        donors.set("platinum_sponsors", arrayFromInfo(DONORS_SPONSORS_PLATINUM));
        donors.set("gold_sponsors", arrayFromInfo(DONORS_SPONSORS_GOLD));
        donors.set("silver_sponsors", arrayFromInfo(DONORS_SPONSORS_SILVER));
        donors.set("diamond_members", arrayFromInfo(DONORS_MEMBERS_DIAMOND));
        donors.set("titanium_members", arrayFromInfo(DONORS_MEMBERS_TITANIUM));
        donors.set("platinum_members", arrayFromInfo(DONORS_MEMBERS_PLATINUM));
        donors.set("gold_members", arrayFromInfo(DONORS_MEMBERS_GOLD));
        return donors;
    }

    // Component copyright table (empty unless populated in license.h).
    JSONValue getCopyrightInfo() const {
        JSONValue components = std::vector<JSONValue>();
        for (int i = 0; i < COPYRIGHT_INFO_COUNT; i++) {
            const ComponentCopyright& cp = COPYRIGHT_INFO[i];
            JSONValue component;
            component.set("name", cp.name);
            JSONValue parts;
            for (int j = 0; j < cp.part_count; j++) {
                const ComponentCopyrightPart& part = cp.parts[j];
                JSONValue partDict;
                partDict.set("files", arrayFromInfoCount(part.files, part.file_count));
                partDict.set("copyright",
                             arrayFromInfoCount(part.copyright_statements, part.copyright_count));
                partDict.set("license", part.license);
                parts.push_back(partDict);
            }
            component.set("parts", parts);
            components.push_back(component);
        }
        return components;
    }

    JSONValue getLicenseInfo() const {
        JSONValue licenses;
        for (int i = 0; i < LICENSE_COUNT; i++) {
            licenses.set(LICENSE_NAMES[i], LICENSE_BODIES[i]);
        }
        return licenses;
    }

    std::string getLicenseText() const { return FM_LICENSE_TEXT; }

    // ---- Architecture ----

    std::string getArchitectureName() const {
#if defined(__x86_64) || defined(__x86_64__) || defined(__amd64__) || defined(_M_X64)
        return "x86_64";
#elif defined(__i386) || defined(__i386__) || defined(_M_IX86)
        return "x86_32";
#elif defined(__aarch64__) || defined(_M_ARM64) || defined(_M_ARM64EC)
        return "arm64";
#elif defined(__arm__) || defined(_M_ARM)
        return "arm32";
#elif defined(__riscv)
        return "rv64";
#elif defined(__powerpc64__)
        return "ppc64";
#elif defined(__loongarch64)
        return "loongarch64";
#elif defined(__wasm64__)
        return "wasm64";
#elif defined(__wasm32__)
        return "wasm32";
#else
        return "unknown";
#endif
    }

    // ---- GPU debug / tracking flags ----

    void setAbortOnGpuErrors(bool p_enabled) { abortOnGpuErrors = p_enabled; }
    bool isAbortOnGpuErrorsEnabled() const { return abortOnGpuErrors; }

    void setGpuIndex(int32_t p_index) { gpuIdx = p_index; }
    int32_t getGpuIndex() const { return gpuIdx; }

    void setValidationLayers(bool p_enabled) { useValidationLayers = p_enabled; }
    bool isValidationLayersEnabled() const { return useValidationLayers; }

    void setGenerateSpirvDebugInfo(bool p_enabled) { generateSpirvDebugInfo = p_enabled; }
    bool isGenerateSpirvDebugInfoEnabled() const { return generateSpirvDebugInfo; }

    void setExtraGpuMemoryTracking(bool p_enabled) { extraGpuMemoryTracking = p_enabled; }
    bool isExtraGpuMemoryTrackingEnabled() const { return extraGpuMemoryTracking; }

    // ---- Accurate breadcrumbs (debug/dev builds only, mirrors Godot) ----

#if defined(FM_DEBUG_ENABLED) || defined(FM_DEV_ENABLED)
    void setAccurateBreadcrumbs(bool p_enabled) { accurateBreadcrumbs = p_enabled; }
    bool isAccurateBreadcrumbsEnabled() const { return accurateBreadcrumbs; }
#endif

    // ---- Print toggles (global print state, mirrors Godot's CoreGlobals) ----

    inline static bool printLineEnabled = true;
    inline static bool printErrorEnabled = true;

    void setPrintToStdout(bool p_enabled) { printLineEnabled = p_enabled; }
    bool isPrintingToStdout() const { return printLineEnabled; }

    void setPrintErrorMessages(bool p_enabled) { printErrorEnabled = p_enabled; }
    bool isPrintingErrorMessages() const { return printErrorEnabled; }

    void printHeader(const std::string& p_string) const {
        if (printHeaderEnabled && printLineEnabled) {
            std::cout << p_string << "\n";
        }
    }

    // Rich (markup) text rendering is not available in FM Engine's plain
    // text Logger; prints the string as-is through printHeader().
    void printHeaderRich(const std::string& p_string) const {
        printHeader(p_string);
    }

    void setPrintHeaderEnabled(bool p_enabled) { printHeaderEnabled = p_enabled; }
    bool isPrintHeaderEnabled() const { return printHeaderEnabled; }

    // ---- Singleton registry ----

    // Registers a singleton. If a singleton with the same name already
    // exists, the existing registration is kept (mirrors Godot's
    // "already exists" failure semantics without aborting).
    void addSingleton(const Singleton& p_singleton) {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        if (singletonPtrs_.find(p_singleton.name) != singletonPtrs_.end()) {
            return;
        }
        singletons_.push_back(p_singleton);
        singletonPtrs_[p_singleton.name] = p_singleton.ptr;
    }

    // Returns the registered object, or nullptr if not registered (mirrors
    // Godot's ERR_FAIL_V_MSG returning nullptr).
    void* getSingletonObject(const std::string& p_name) const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        auto it = singletonPtrs_.find(p_name);
        if (it == singletonPtrs_.end()) {
            return nullptr;
        }
#ifdef FM_TOOLS_ENABLED
        if (!isEditorHint() && isSingletonEditorOnlyLocked(p_name)) {
            return nullptr;
        }
#endif
        return it->second;
    }

    bool isSingletonUserCreated(const std::string& p_name) const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        return isSingletonUserCreatedLocked(p_name);
    }

    bool isSingletonEditorOnly(const std::string& p_name) const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        return isSingletonEditorOnlyLocked(p_name);
    }

    void removeSingleton(const std::string& p_name) {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        if (singletonPtrs_.find(p_name) == singletonPtrs_.end()) {
            return;
        }
        for (auto it = singletons_.begin(); it != singletons_.end(); ++it) {
            if (it->name == p_name) {
                singletons_.erase(it);
                break;
            }
        }
        singletonPtrs_.erase(p_name);
    }

    bool hasSingleton(const std::string& p_name) const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        return singletonPtrs_.find(p_name) != singletonPtrs_.end();
    }

    // Appends all visible singletons. Editor-only singletons are skipped
    // outside the editor (mirrors Godot's TOOLS_ENABLED behavior).
    void getSingletons(std::vector<Singleton>& p_singletons) const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        for (const Singleton& s : singletons_) {
#ifdef FM_TOOLS_ENABLED
            if (!isEditorHint() && s.editor_only) {
                continue;
            }
#endif
            p_singletons.push_back(s);
        }
    }

    // ---- Paths ----

    void setWriteMoviePath(const std::string& p_path) { writeMoviePath = p_path; }
    std::string getWriteMoviePath() const { return writeMoviePath; }

    void setShaderCachePath(const std::string& p_path) { shaderCachePath = p_path; }
    std::string getShaderCachePath() const { return shaderCachePath; }

    // ---- Editor ----

    void setEmbeddedInEditor(bool p_enabled) { embeddedInEditor = p_enabled; }
    bool isEmbeddedInEditor() const { return embeddedInEditor; }

    // Whether the engine is running inside an editor context (used to gate
    // editor-only singletons, mirrors Godot's is_editor_hint()).
    bool isEditorHint() const { return embeddedInEditor; }

private:
    // Helpers that assume mutex_ is already held.
    bool isSingletonUserCreatedLocked(const std::string& p_name) const {
        for (const Singleton& s : singletons_) {
            if (s.name == p_name && s.user_created) {
                return true;
            }
        }
        return false;
    }

    bool isSingletonEditorOnlyLocked(const std::string& p_name) const {
        for (const Singleton& s : singletons_) {
            if (s.name == p_name && s.editor_only) {
                return true;
            }
        }
        return false;
    }

    static JSONValue arrayFromInfo(const char* const* p_info_list) {
        JSONValue arr = std::vector<JSONValue>();
        for (int i = 0; p_info_list[i] != nullptr; i++) {
            arr.push_back(JSONValue(p_info_list[i]));
        }
        return arr;
    }

    static JSONValue arrayFromInfoCount(const char* const* p_info_list, int p_info_count) {
        JSONValue arr = std::vector<JSONValue>();
        for (int i = 0; i < p_info_count; i++) {
            arr.push_back(JSONValue(p_info_list[i]));
        }
        return arr;
    }

    inline static Engine* singleton = nullptr;

    int maxFps = 0;
    int audioOutputLatency = 1;
    uint64_t framesDrawn = 0;
    int serverSyncs = 0;
    bool frameServerSynced = false;
    uint32_t frameDelay = 0;

    bool printHeaderEnabled = false;

    bool abortOnGpuErrors = false;
    int32_t gpuIdx = 0;
    bool useValidationLayers = false;
    bool generateSpirvDebugInfo = false;
    bool extraGpuMemoryTracking = false;
#if defined(FM_DEBUG_ENABLED) || defined(FM_DEV_ENABLED)
    bool accurateBreadcrumbs = false;
#endif

    bool embeddedInEditor = false;

    std::string writeMoviePath;
    std::string shaderCachePath;

    mutable FM_MUTEX mutex_;
    std::vector<Singleton> singletons_;
    std::map<std::string, void*> singletonPtrs_;
};

} // namespace fm
