#pragma once
// FM Engine — Asset import pipeline with cache.
//
// Mirrors Godot's and Defold's asset import pipelines: source assets are
// processed by per-extension importers, and the result is cached with a
// sidecar metadata file so unchanged assets are not re-imported.
//
// FM Engine adaptation:
//   - Importers are registered per file extension and produce an
//     ImportedAsset (type + serialized data).
//   - A cache sidecar (<asset>.import.json) records the source path,
//     importer, content hash, timestamp and settings. import() skips
//     re-import when the cache is valid (hash matches, importer matches).
//   - The pipeline itself is backend-neutral; RHI upload/inspector
//     integration happens in shared/AssetManager.h on top of the result.

#include "core/JSON.h"

#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fm {

struct ImportContext {
    std::string sourcePath;
    std::string settingsJson; // serialized import settings
};

struct ImportedAsset {
    std::string name;
    std::string type;   // e.g. "texture", "mesh", "font"
    JSONValue data;     // serialized imported data
};

using ImporterFn = std::function<ImportedAsset(const ImportContext&)>;

struct ImportCacheEntry {
    std::string sourcePath;
    std::string importer;
    std::string type;
    std::string hash;
    double timestamp = 0.0;
    std::string settingsJson;
    JSONValue imported;
};

class ImportPipeline {
public:
    // Registers an importer for a file extension (e.g. "png", "fnt").
    void registerImporter(const std::string& p_extension, ImporterFn p_fn) {
        importers_[normalizeExt(p_extension)] = std::move(p_fn);
    }

    bool hasImporter(const std::string& p_extension) const {
        return importers_.find(normalizeExt(p_extension)) != importers_.end();
    }

    // Imports the asset at p_path. Returns the imported asset, or a failed
    // result when no importer is registered or the file cannot be read.
    // When the cache is valid, the cached result is returned without
    // calling the importer (cache hit).
    ImportedAsset import(const std::string& p_path,
                         const std::string& p_settingsJson = "") {
        std::string ext = normalizeExt(extensionOf(p_path));
        auto it = importers_.find(ext);
        if (it == importers_.end()) {
            return {pathFilename(p_path), "", JSONValue()};
        }

        ImportCacheEntry cached = readCache(p_path);
        std::string currentHash = hashFile(p_path);
        if (!cached.sourcePath.empty() &&
            cached.hash == currentHash &&
            cached.importer == ext &&
            cached.settingsJson == p_settingsJson) {
            lastCacheHit_ = true;
            return ImportedAsset{pathFilename(p_path), cached.type, cached.imported};
        }

        lastCacheHit_ = false;
        ImportContext ctx;
        ctx.sourcePath = p_path;
        ctx.settingsJson = p_settingsJson;
        ImportedAsset result = it->second(ctx);
        result.name = pathFilename(p_path);

        ImportCacheEntry entry;
        entry.sourcePath = p_path;
        entry.importer = ext;
        entry.type = result.type;
        entry.hash = currentHash;
        entry.timestamp = 0.0; // filled by caller via setTimestamp if needed
        entry.settingsJson = p_settingsJson;
        entry.imported = result.data;
        writeCache(p_path, entry);
        return result;
    }

    bool lastCacheHit() const { return lastCacheHit_; }

    // Recomputes the content hash of a file (FNV-1a over file bytes).
    static std::string hashFile(const std::string& p_path) {
        std::FILE* f = std::fopen(p_path.c_str(), "rb");
        if (!f) return "";
        uint64_t hash = 1469598103934665603ULL; // FNV-1a 64-bit offset
        int byte;
        while ((byte = std::fgetc(f)) != EOF) {
            hash ^= static_cast<uint64_t>(byte);
            hash *= 1099511628211ULL;
        }
        std::fclose(f);
        return std::to_string(hash);
    }

private:
    static std::string extensionOf(const std::string& p_path) {
        size_t dot = p_path.find_last_of('.');
        size_t slash = p_path.find_last_of("/\\");
        if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
            return "";
        }
        return p_path.substr(dot + 1);
    }

    static std::string normalizeExt(const std::string& p_ext) {
        std::string e = p_ext;
        for (char& c : e) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return e;
    }

    static std::string pathFilename(const std::string& p_path) {
        size_t slash = p_path.find_last_of("/\\");
        return slash == std::string::npos ? p_path : p_path.substr(slash + 1);
    }

    static std::string cachePath(const std::string& p_path) {
        return p_path + ".import.json";
    }

    ImportCacheEntry readCache(const std::string& p_path) {
        std::FILE* f = std::fopen(cachePath(p_path).c_str(), "rb");
        if (!f) return {};
        std::string text;
        char buf[512];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
            text.append(buf, n);
        }
        std::fclose(f);
        JSONValue root;
        if (!JSONValue::parse(text, root, nullptr) || !root.is_object()) {
            return {};
        }
        ImportCacheEntry entry;
        entry.sourcePath = root.get("source", std::string());
        entry.importer = root.get("importer", std::string());
        entry.type = root.get("type", std::string());
        entry.hash = root.get("hash", std::string());
        entry.settingsJson = root.get("settings", std::string());
        const JSONValue* imported = root.find("imported");
        entry.imported = imported ? *imported : JSONValue();
        return entry;
    }

    void writeCache(const std::string& p_path, const ImportCacheEntry& p_entry) {
        JSONValue root;
        root.set("source", p_entry.sourcePath);
        root.set("importer", p_entry.importer);
        root.set("type", p_entry.type);
        root.set("hash", p_entry.hash);
        root.set("settings", p_entry.settingsJson);
        root.set("imported", p_entry.imported);
        std::string text = root.dump(2);
        std::FILE* f = std::fopen(cachePath(p_path).c_str(), "wb");
        if (!f) return;
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
    }

    std::map<std::string, ImporterFn> importers_;
    bool lastCacheHit_ = false;
};

} // namespace fm
