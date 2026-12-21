// ============================================================================
// FM Engine — Hot-Reload System (Step 24a)
// ----------------------------------------------------------------------------
// Asset & script hot-reload during editing. Watches files for modification
// and triggers reload callbacks without restarting the engine.
//
// Provides:
//   - FileWatcher: polls a directory (or single file) for changes,
//     reports which files were modified since the last poll
//   - HotReloadManager: manages reload callbacks per file path/extension,
//     polls watched files, and dispatches reload events to callbacks
//   - ReloadableAsset: base interface for assets that support hot-reload
//   - ReloadableScript: base interface for scripts that support hot-reload
//
// The system is poll-based (no platform-specific file-watching APIs) for
// portability. Callbacks are invoked on the thread that calls poll().
// ============================================================================
#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// FileWatcher — polls files for modification
// ============================================================================

class FileWatcher {
public:
    // Default constructor — creates an empty watcher.
    FileWatcher() = default;

    // Watches a single file. Returns true if the file exists at start.
    explicit FileWatcher(const std::string& path) {
        watch(path);
    }

    // Adds a file to the watch list. Returns true if the file exists.
    bool watch(const std::string& path) {
        std::lock_guard<std::mutex> lock(mutex_);
        FileState state;
        state.exists = fileExists(path);
        if (state.exists) {
            state.mtime = getModificationTime(path);
            state.size = getFileSize(path);
        }
        files_[path] = state;
        return state.exists;
    }

    // Stops watching a file.
    void unwatch(const std::string& path) {
        std::lock_guard<std::mutex> lock(mutex_);
        files_.erase(path);
    }

    // Stops watching all files.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        files_.clear();
    }

    // Returns the list of files that have been modified since the last
    // call to poll(). A file is "modified" if its mtime or size changed,
    // or if it was newly created. Deleted files are also reported.
    std::vector<std::string> poll() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> changed;

        for (auto it = files_.begin(); it != files_.end();) {
            const std::string& path = it->first;
            FileState& state = it->second;

            bool exists = fileExists(path);
            if (exists) {
                auto newMtime = getModificationTime(path);
                auto newSize = getFileSize(path);
                if (!state.exists || newMtime != state.mtime ||
                    newSize != state.size) {
                    changed.push_back(path);
                    state.exists = true;
                    state.mtime = newMtime;
                    state.size = newSize;
                }
                ++it;
            } else {
                // File was deleted.
                if (state.exists) {
                    changed.push_back(path);
                }
                state.exists = false;
                state.mtime = 0;
                state.size = 0;
                ++it;
            }
        }
        return changed;
    }

    // Returns all currently watched file paths.
    std::vector<std::string> watchedFiles() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> result;
        result.reserve(files_.size());
        for (const auto& [path, _] : files_)
            result.push_back(path);
        return result;
    }

    std::size_t watchCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return files_.size();
    }

private:
    struct FileState {
        bool exists = false;
        std::int64_t mtime = 0;
        std::int64_t size = 0;
    };

    static bool fileExists(const std::string& path) {
        std::FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return false;
        std::fclose(f);
        return true;
    }

    static std::int64_t getFileSize(const std::string& path) {
        std::FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return 0;
        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        std::fclose(f);
        return sz;
    }

    static std::int64_t getModificationTime(const std::string& path) {
        std::FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return 0;
        int fd = fileno(f);
        struct stat st;
        if (fstat(fd, &st) == 0) {
            std::fclose(f);
            // Use nanosecond-precision mtime for sub-second change detection.
            return static_cast<std::int64_t>(st.st_mtime) * 1000000000LL +
                   static_cast<std::int64_t>(st.st_mtim.tv_nsec);
        }
        std::fclose(f);
        return 0;
    }

    std::unordered_map<std::string, FileState> files_;
    mutable std::mutex mutex_;
};

// ============================================================================
// Hot-reload event types
// ============================================================================

enum class ReloadEvent {
    Modified,   // file was modified (content changed)
    Created,    // file was newly created
    Deleted,    // file was deleted
};

// ============================================================================
// ReloadableAsset — base interface for hot-reloadable assets
// ============================================================================

class ReloadableAsset {
public:
    virtual ~ReloadableAsset() = default;

    // Returns the file path this asset was loaded from.
    virtual std::string sourcePath() const = 0;

    // Reloads the asset from its source file. Returns true on success.
    virtual bool reload() = 0;

    // Returns true if the asset is currently valid (loaded successfully).
    virtual bool isValid() const = 0;

    // Timestamp of the last successful load/reload.
    virtual std::int64_t lastLoadTime() const = 0;
};

// ============================================================================
// ReloadableScript — base interface for hot-reloadable scripts
// ============================================================================

class ReloadableScript {
public:
    virtual ~ReloadableScript() = default;

    // Returns the file path this script was loaded from.
    virtual std::string sourcePath() const = 0;

    // Recompiles/reloads the script from its source file.
    // Returns true on success.
    virtual bool reload() = 0;

    // Returns true if the script is currently valid (compiled successfully).
    virtual bool isValid() const = 0;

    // Timestamp of the last successful compile/reload.
    virtual std::int64_t lastCompileTime() const = 0;
};

// ============================================================================
// HotReloadManager — manages reload callbacks and dispatches events
// ============================================================================

class HotReloadManager {
public:
    using ReloadCallback = std::function<void(const std::string& path,
                                              ReloadEvent event)>;

    HotReloadManager() = default;

    // Registers a reload callback for a specific file path.
    void registerCallback(const std::string& path, ReloadCallback callback) {
        std::lock_guard<std::mutex> lock(mutex_);
        callbacks_[path] = std::move(callback);
        watcher_.watch(path);
    }

    // Registers a reload callback for all files with a given extension
    // (e.g. ".script", ".json"). The callback fires for any watched file
    // matching the extension.
    void registerExtensionCallback(const std::string& extension,
                                   ReloadCallback callback) {
        std::lock_guard<std::mutex> lock(mutex_);
        extensionCallbacks_[extension] = std::move(callback);
    }

    // Registers a ReloadableAsset for automatic hot-reload.
    void registerAsset(ReloadableAsset* asset) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::string path = asset->sourcePath();
        assets_[path] = asset;
        watcher_.watch(path);
    }

    // Registers a ReloadableScript for automatic hot-reload.
    void registerScript(ReloadableScript* script) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::string path = script->sourcePath();
        scripts_[path] = script;
        watcher_.watch(path);
    }

    // Stops watching a file and removes its callbacks.
    void unregister(const std::string& path) {
        std::lock_guard<std::mutex> lock(mutex_);
        callbacks_.erase(path);
        assets_.erase(path);
        scripts_.erase(path);
        watcher_.unwatch(path);
    }

    // Watches a new file without a callback (just for monitoring).
    void watch(const std::string& path) {
        watcher_.watch(path);
    }

    // Stops watching a file.
    void unwatch(const std::string& path) {
        watcher_.unwatch(path);
    }

    // Polls all watched files and dispatches reload events to callbacks.
    // Returns the number of files that changed.
    std::size_t poll() {
        auto changed = watcher_.poll();
        if (changed.empty()) return 0;

        for (const auto& path : changed) {
            // Determine the event type.
            ReloadEvent event = ReloadEvent::Modified;
            // (FileWatcher already merged create/modify/delete into one
            //  list; we treat all as Modified since the watcher tracks
            //  existence transitions.)

            // Dispatch to path-specific callback.
            {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = callbacks_.find(path);
                if (it != callbacks_.end()) {
                    it->second(path, event);
                }
            }

            // Dispatch to extension-specific callback.
            std::string ext = getExtension(path);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = extensionCallbacks_.find(ext);
                if (it != extensionCallbacks_.end()) {
                    it->second(path, event);
                }
            }

            // Auto-reload registered assets.
            {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = assets_.find(path);
                if (it != assets_.end() && it->second) {
                    it->second->reload();
                }
            }

            // Auto-reload registered scripts.
            {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = scripts_.find(path);
                if (it != scripts_.end() && it->second) {
                    it->second->reload();
                }
            }
        }
        return changed.size();
    }

    // Returns the number of watched files.
    std::size_t watchCount() const {
        return watcher_.watchCount();
    }

    // Returns all watched file paths.
    std::vector<std::string> watchedFiles() const {
        return watcher_.watchedFiles();
    }

    // Returns the number of registered assets.
    std::size_t assetCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return assets_.size();
    }

    // Returns the number of registered scripts.
    std::size_t scriptCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return scripts_.size();
    }

    // Returns the number of path-specific callbacks.
    std::size_t callbackCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return callbacks_.size();
    }

    // Clears all callbacks, assets, and scripts (stops watching).
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        callbacks_.clear();
        extensionCallbacks_.clear();
        assets_.clear();
        scripts_.clear();
        watcher_.clear();
    }

private:
    static std::string getExtension(const std::string& path) {
        std::size_t dot = path.find_last_of('.');
        if (dot == std::string::npos) return "";
        return path.substr(dot);
    }

    FileWatcher watcher_;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, ReloadCallback> callbacks_;
    std::unordered_map<std::string, ReloadCallback> extensionCallbacks_;
    std::unordered_map<std::string, ReloadableAsset*> assets_;
    std::unordered_map<std::string, ReloadableScript*> scripts_;
};

} // namespace fm
