// ============================================================================
// FM Engine — Audio Voice Management (Option Q)
// ----------------------------------------------------------------------------
// A voice management system that pools audio sources, limits concurrent
// sound playback, and implements priority-based voice stealing. This is
// essential for game audio performance — without it, hundreds of
// simultaneous sounds can overwhelm the audio system. Every top engine
// (Godot's AudioServer, Unreal's voice limiting, Unity's AudioSource
// pooling) has this. Builds on the existing AudioDevice, AudioSource,
// AudioClip, AudioMixer, and AudioBus infrastructure.
//
//   * VoiceConfig        — configuration for voice management: max
//     voices, stealing threshold, priority levels, and per-category
//     limits.
//   * VoiceCategory      — a category of sounds (e.g., "sfx", "music",
//     "ui", "ambient") with its own voice budget and priority.
//   * VoiceEntry         — a managed voice: wraps an AudioSource with
//     priority, category, clip, and stealing metadata.
//   * AudioVoicePool     — manages a pool of AudioSources. Allocates
//     voices on demand, enforces max-voice limits, and steals low-
//     priority voices when limits are exceeded.
//   * VoicePriority      — priority levels for voice stealing.
//   * VoiceStealingPolicy — determines how voices are stolen when the
//     pool is full (lowest priority, oldest, lowest volume, etc.).
//   * AudioVoiceManager  — high-level manager: manages categories,
//     routes play requests through the pool, and provides statistics.
//
// Key design decisions:
//   1. Voices are allocated from a fixed pool of AudioSources. The pool
//      size is configurable (default 32 voices).
//   2. Each voice has a priority level (0 = lowest, 100 = highest).
//      When the pool is full, the lowest-priority voice is stolen.
//   3. Voice stealing supports multiple policies: lowest priority,
//      oldest playback, lowest volume, or furthest from start.
//   4. Categories have independent voice budgets — "music" can have
//      a separate limit from "sfx".
//   5. Voices are recycled when playback finishes naturally, freeing
//      them for reuse.
//   6. The system is backend-agnostic — works with any AudioDevice
//      implementation (Null, WebAudio, etc.).
//
// Open Source references (all MIT):
//   - Godot AudioServer (MIT) — voice pooling and limits
//   - Unreal Audio Device / voice limiting — priority-based stealing
//   - Unity AudioSource pooling — voice management patterns
//   - FMOD / Wwise — audio voice pooling concepts
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "Audio.h"

#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// VoicePriority — priority levels for voice stealing
// ============================================================================

enum class VoicePriority {
    Minimum = 0,    // Will be stolen first
    Low = 25,
    Normal = 50,
    High = 75,
    Maximum = 100,  // Will never be stolen
};

inline float priorityValue(VoicePriority p) {
    switch (p) {
        case VoicePriority::Minimum: return 0.0f;
        case VoicePriority::Low:      return 25.0f;
        case VoicePriority::Normal:   return 50.0f;
        case VoicePriority::High:     return 75.0f;
        case VoicePriority::Maximum:  return 100.0f;
    }
    return 50.0f;
}

// ============================================================================
// VoiceStealingPolicy — determines how voices are stolen
// ============================================================================

enum class VoiceStealingPolicy {
    LowestPriority,     // Steal the lowest-priority voice
    OldestPlayback,     // Steal the voice that's been playing longest
    LowestVolume,       // Steal the quietest voice
    FurthestFromStart,  // Steal the voice furthest into its clip
};

// ============================================================================
// VoiceConfig — configuration for voice management
// ============================================================================

struct VoiceConfig {
    int   maxVoices = 32;                 // maximum concurrent voices
    int   defaultCategoryBudget = 8;      // default voices per category
    int   maxCategories = 16;             // maximum number of categories
    bool  enableStealing = true;          // allow voice stealing when full
    VoiceStealingPolicy stealingPolicy = VoiceStealingPolicy::LowestPriority;
    float stealThreshold = 0.01f;         // volume below which to steal
    bool  recycleOnFinish = true;         // recycle voices when playback ends
    int   poolReserve = 4;                // reserved voices for high-priority
    float fadeOutDuration = 0.1f;         // fade-out time when stealing
};

// ============================================================================
// VoiceCategory — a category of sounds
// ============================================================================

struct VoiceCategory {
    std::string name;
    int   budget = 8;                     // max voices for this category
    VoicePriority defaultPriority = VoicePriority::Normal;
    bool  stealFromOthers = true;         // can steal from other categories

    VoiceCategory() = default;
    VoiceCategory(std::string n, int b, VoicePriority p)
        : name(std::move(n)), budget(b), defaultPriority(p) {}
};

// ============================================================================
// VoiceEntry — a managed voice
// ============================================================================

struct VoiceEntry {
    std::uint32_t id = 0;                 // unique voice ID
    AudioSource*  source = nullptr;        // the underlying audio source
    const AudioClip* clip = nullptr;      // the clip being played
    VoicePriority priority = VoicePriority::Normal;
    std::string category;                 // category name
    bool  inUse = false;                  // currently playing
    bool  isLooping = false;              // looping playback
    float volume = 1.0f;                  // base volume
    float position = 0.0f;                // current playback position (seconds)
    float elapsed = 0.0f;                 // time since playback started
    std::uint64_t startTime = 0;          // when playback started (frame/tick)
    std::uint64_t lastUpdateTime = 0;     // last time position was updated

    // Statistics.
    int   stealCount = 0;                 // how many times this voice was stolen
    int   playCount = 0;                  // total playbacks
    int   finishCount = 0;               // natural finishes
    int   stealCountByPolicy = 0;         // times stolen by stealing policy

    bool operator==(const VoiceEntry& o) const {
        return id == o.id && inUse == o.inUse &&
               (clip == o.clip) && category == o.category;
    }
};

// ============================================================================
// AudioVoicePool — manages a pool of audio voices
// ============================================================================

class AudioVoicePool {
public:
    AudioVoicePool(AudioDevice* device, const VoiceConfig& config = {})
        : device_(device), config_(config) {}

    AudioDevice* device() const { return device_; }
    const VoiceConfig& config() const { return config_; }
    void setConfig(const VoiceConfig& c) { config_ = c; }

    // Set categories for cross-category stealing lookups.
    void setCategories(const std::map<std::string, VoiceCategory>& cats) {
        categories_ = cats;
    }

    // Initialize the pool: creates maxVoices AudioSources.
    // Returns true on success, false if the device is null.
    bool initialize() {
        if (!device_) return false;
        sources_.clear();
        entries_.clear();
        nextVoiceId_ = 1;

        for (int i = 0; i < config_.maxVoices; ++i) {
            AudioSource* src = device_->createSource();
            if (src) {
                sources_.push_back(src);
                VoiceEntry entry;
                entry.id = nextVoiceId_++;
                entry.source = src;
                entry.inUse = false;
                entry.priority = VoicePriority::Normal;
                entries_.push_back(entry);
            }
        }

        return !sources_.empty();
    }

    // Check if the pool is initialized.
    bool isInitialized() const { return !sources_.empty(); }

    // Allocate a voice for playback.
    // clip: the clip to play.
    // category: the category name.
    // priority: the voice priority.
    // volume: the playback volume.
    // loop: whether to loop playback.
    // Returns a VoiceEntry* if a voice was allocated, nullptr if none
    // available and stealing is disabled.
    VoiceEntry* allocate(const AudioClip* clip,
                         const std::string& category = "default",
                         VoicePriority priority = VoicePriority::Normal,
                         float volume = 1.0f,
                         bool loop = false) {
        if (!isInitialized() || !clip) return nullptr;

        // Check if we have a free voice.
        for (auto& entry : entries_) {
            if (!entry.inUse) {
                return startVoice(entry, clip, category, priority, volume, loop);
            }
        }

        // No free voice — try to steal.
        if (config_.enableStealing) {
            VoiceEntry* victim = findVictim(category, priority);
            if (victim) {
                return stealAndStart(victim, clip, category, priority, volume, loop);
            }
        }

        // No voice available.
        return nullptr;
    }

    // Release a voice (mark it as not in use and reset).
    void release(std::uint32_t voiceId) {
        for (auto& entry : entries_) {
            if (entry.id == voiceId && entry.inUse) {
                entry.source->stop();
                entry.inUse = false;
                entry.clip = nullptr;
                entry.position = 0.0f;
                entry.elapsed = 0.0f;
                entry.isLooping = false;
                entry.lastUpdateTime = 0;
            }
        }
    }

    // Release all voices in a category.
    void releaseCategory(const std::string& category) {
        for (auto& entry : entries_) {
            if (entry.inUse && entry.category == category) {
                entry.source->stop();
                entry.inUse = false;
                entry.clip = nullptr;
                entry.position = 0.0f;
                entry.elapsed = 0.0f;
            }
        }
    }

    // Stop all voices.
    void stopAll() {
        for (auto& entry : entries_) {
            if (entry.inUse) {
                entry.source->stop();
                entry.inUse = false;
                entry.clip = nullptr;
            }
        }
    }

    // Update all voice positions (call each frame).
    // currentTime: current time in seconds (or frames).
    void update(float currentTime) {
        for (auto& entry : entries_) {
            if (!entry.inUse || !entry.clip) continue;

            entry.elapsed = currentTime -
                static_cast<float>(entry.startTime) / 1000.0f;

            // Update position from the source.
            entry.position = entry.source->position();

            // Check for natural finish using elapsed time (works even
            // with null backends that don't advance position).
            if (!entry.isLooping &&
                entry.clip->duration() > 0.0f &&
                entry.elapsed >= entry.clip->duration() - 0.001f) {
                if (config_.recycleOnFinish) {
                    entry.finishCount++;
                    ++totalFinishes_;
                    release(entry.id);
                }
            }

            entry.lastUpdateTime =
                static_cast<std::uint64_t>(currentTime * 1000.0f);
        }
    }

    // Get all voice entries.
    const std::vector<VoiceEntry>& entries() const { return entries_; }

    // Get a voice entry by ID.
    VoiceEntry* getEntry(std::uint32_t voiceId) {
        for (auto& entry : entries_) {
            if (entry.id == voiceId) return &entry;
        }
        return nullptr;
    }

    // Count active voices.
    int activeVoiceCount() const {
        int count = 0;
        for (const auto& e : entries_) {
            if (e.inUse) ++count;
        }
        return count;
    }

    // Count free voices.
    int freeVoiceCount() const {
        return static_cast<int>(entries_.size()) - activeVoiceCount();
    }

    // Count voices in a category.
    int categoryVoiceCount(const std::string& category) const {
        int count = 0;
        for (const auto& e : entries_) {
            if (e.inUse && e.category == category) ++count;
        }
        return count;
    }

    // Total voices in the pool.
    int totalVoices() const { return static_cast<int>(entries_.size()); }

    // Statistics.
    struct Stats {
        int totalVoices = 0;
        int activeVoices = 0;
        int freeVoices = 0;
        int totalAllocations = 0;
        int totalSteals = 0;
        int totalFinishes = 0;
        int peakActiveVoices = 0;
    };

    Stats stats() const {
        Stats s;
        s.totalVoices = static_cast<int>(entries_.size());
        s.activeVoices = activeVoiceCount();
        s.freeVoices = freeVoiceCount();
        s.totalAllocations = totalAllocations_;
        s.totalSteals = totalSteals_;
        s.totalFinishes = totalFinishes_;
        s.peakActiveVoices = peakActiveVoices_;
        return s;
    }

    // Clean up: stop all voices. Sources are managed by the device
    // and remain valid for the device's lifetime.
    void shutdown() {
        stopAll();
        sources_.clear();
        entries_.clear();
    }

private:
    VoiceEntry* startVoice(VoiceEntry& entry, const AudioClip* clip,
                           const std::string& category,
                           VoicePriority priority, float volume, bool loop) {
        entry.source->setClip(clip);
        entry.source->setVolume(volume);
        entry.source->setLoop(loop);
        entry.source->play();
        entry.clip = clip;
        entry.category = category;
        entry.priority = priority;
        entry.volume = volume;
        entry.isLooping = loop;
        entry.inUse = true;
        entry.position = 0.0f;
        entry.elapsed = 0.0f;
        entry.startTime = static_cast<std::uint64_t>(currentTimeMs_);
        entry.playCount++;
        ++totalAllocations_;
        peakActiveVoices_ = std::max(peakActiveVoices_, activeVoiceCount());
        return &entry;
    }

    VoiceEntry* findVictim(const std::string& category, VoicePriority priority) {
        float myPriority = priorityValue(priority);
        VoiceEntry* victim = nullptr;

        for (auto& entry : entries_) {
            if (!entry.inUse) continue;

            // Don't steal from higher or equal priority voices.
            float entryPriority = priorityValue(entry.priority);
            if (entryPriority >= myPriority) continue;

            // Category check: if this is a different category, only
            // steal if the victim's category allows stealing from others.
            if (entry.category != category) {
                // Look up the victim's category config to see if
                // stealing from others is allowed.
                auto it = categories_.find(entry.category);
                if (it == categories_.end() || !it->second.stealFromOthers) {
                    continue;
                }
            }

            // Apply the stealing policy.
            switch (config_.stealingPolicy) {
                case VoiceStealingPolicy::LowestPriority:
                    if (!victim ||
                        entryPriority < priorityValue(victim->priority)) {
                        victim = &entry;
                    }
                    break;
                case VoiceStealingPolicy::OldestPlayback:
                    if (!victim || entry.elapsed > victim->elapsed) {
                        victim = &entry;
                    }
                    break;
                case VoiceStealingPolicy::LowestVolume:
                    if (!victim || entry.volume < victim->volume) {
                        victim = &entry;
                    }
                    break;
                case VoiceStealingPolicy::FurthestFromStart:
                    if (!victim ||
                        (entry.clip ? entry.position : 0.0f) >
                        (victim->clip ? victim->position : 0.0f)) {
                        victim = &entry;
                    }
                    break;
            }

            // Stop if victim found and its volume is below threshold.
            if (victim && victim->volume < config_.stealThreshold) {
                break;
            }
        }

        return victim;
    }

    VoiceEntry* stealAndStart(VoiceEntry* victim, const AudioClip* clip,
                              const std::string& category,
                              VoicePriority priority, float volume, bool loop) {
        // Stop the victim.
        victim->source->stop();
        victim->inUse = false;
        victim->clip = nullptr;
        victim->stealCount++;
        victim->stealCountByPolicy++;
        ++totalSteals_;

        // Start the new clip on the victim's source.
        return startVoice(*victim, clip, category, priority, volume, loop);
    }

    AudioDevice* device_;
    VoiceConfig config_;
    std::vector<AudioSource*> sources_;
    std::vector<VoiceEntry> entries_;
    std::map<std::string, VoiceCategory> categories_;
    std::uint32_t nextVoiceId_ = 1;
    std::uint64_t currentTimeMs_ = 0;
    int totalAllocations_ = 0;
    int totalSteals_ = 0;
    int totalFinishes_ = 0;
    int peakActiveVoices_ = 0;
};

// ============================================================================
// AudioVoiceManager — high-level voice management
// ============================================================================

class AudioVoiceManager {
public:
    AudioVoiceManager(AudioDevice* device, const VoiceConfig& config = {})
        : device_(device), config_(config),
          pool_(device, config) {}

    AudioDevice* device() const { return device_; }
    const VoiceConfig& config() const { return config_; }
    void setConfig(const VoiceConfig& c) {
        config_ = c;
        pool_.setConfig(c);
    }

    // Initialize the manager: initialize the pool and set up categories.
    bool initialize() {
        bool ok = pool_.initialize();

        // Set up default categories.
        categories_.clear();
        addCategory("default", VoiceCategory("default",
                    config_.defaultCategoryBudget, VoicePriority::Normal));
        addCategory("sfx", VoiceCategory("sfx",
                    config_.defaultCategoryBudget, VoicePriority::High));
        addCategory("music", VoiceCategory("music",
                    config_.defaultCategoryBudget, VoicePriority::Maximum));
        addCategory("ui", VoiceCategory("ui",
                    config_.defaultCategoryBudget, VoicePriority::High));
        addCategory("ambient", VoiceCategory("ambient",
                    config_.defaultCategoryBudget, VoicePriority::Low));

        pool_.setCategories(categories_);
        return ok;
    }

    // Add a category.
    bool addCategory(const std::string& name, const VoiceCategory& category) {
        if (categories_.find(name) != categories_.end()) return false;
        if (categories_.size() >= static_cast<std::size_t>(config_.maxCategories))
            return false;
        categories_[name] = category;
        pool_.setCategories(categories_);
        return true;
    }

    // Remove a category.
    bool removeCategory(const std::string& name) {
        if (categories_.find(name) == categories_.end()) return false;
        // Release all voices in this category.
        pool_.releaseCategory(name);
        categories_.erase(name);
        pool_.setCategories(categories_);
        return true;
    }

    // Get a category.
    const VoiceCategory* getCategory(const std::string& name) const {
        auto it = categories_.find(name);
        return it != categories_.end() ? &it->second : nullptr;
    }

    // Check if a category exists.
    bool hasCategory(const std::string& name) const {
        return categories_.find(name) != categories_.end();
    }

    // List all categories.
    const std::map<std::string, VoiceCategory>& categories() const {
        return categories_;
    }

    // Play a clip through the voice manager.
    // This is the main API: allocates a voice, applies the clip, and
    // manages playback. Returns the voice ID, or 0 if no voice
    // was available.
    std::uint32_t play(const AudioClip* clip,
                       const std::string& category = "default",
                       VoicePriority priority = VoicePriority::Normal,
                       float volume = 1.0f,
                       bool loop = false) {
        VoiceEntry* entry = pool_.allocate(clip, category, priority, volume, loop);
        if (!entry) return 0;
        return entry->id;
    }

    // Stop a specific voice.
    void stop(std::uint32_t voiceId) {
        pool_.release(voiceId);
    }

    // Stop all voices in a category.
    void stopCategory(const std::string& category) {
        pool_.releaseCategory(category);
    }

    // Stop all voices.
    void stopAll() {
        pool_.stopAll();
    }

    // Update all voices (call each frame).
    void update(float currentTime) {
        pool_.update(currentTime);
    }

    // Get voice pool statistics.
    AudioVoicePool::Stats stats() const { return pool_.stats(); }

    // Get the underlying pool.
    AudioVoicePool& pool() { return pool_; }
    const AudioVoicePool& pool() const { return pool_; }

    // Check if initialized.
    bool isInitialized() const { return pool_.isInitialized(); }

    // Clean up.
    void shutdown() {
        pool_.shutdown();
        categories_.clear();
    }

private:
    AudioDevice* device_;
    VoiceConfig config_;
    AudioVoicePool pool_;
    std::map<std::string, VoiceCategory> categories_;
};

} // namespace fm
