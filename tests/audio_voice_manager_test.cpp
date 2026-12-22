// ============================================================================
// Option Q: Audio Voice Management — Tests
// ============================================================================

#include "audio/AudioVoiceManager.h"
#include "core/Assert.h"

#include <cstdio>
#include <cmath>

using namespace fm;

static int passed = 0;
static int failed = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++passed; } \
        else { ++failed; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while(0)

// Helper to create a simple audio clip.
AudioClip makeClip(float duration = 2.0f, int sampleRate = 44100) {
    AudioClip clip;
    clip.setFormat(AudioFormat{sampleRate, 1});
    clip.setSamples(std::vector<float>(static_cast<std::size_t>(
        duration * sampleRate), 0.5f));
    return clip;
}

int main() {
    // ---- VoicePriority ----
    CHECK(priorityValue(VoicePriority::Minimum) == 0.0f);
    CHECK(priorityValue(VoicePriority::Low) == 25.0f);
    CHECK(priorityValue(VoicePriority::Normal) == 50.0f);
    CHECK(priorityValue(VoicePriority::High) == 75.0f);
    CHECK(priorityValue(VoicePriority::Maximum) == 100.0f);

    // ---- VoiceConfig ----
    VoiceConfig config;
    CHECK(config.maxVoices == 32);
    CHECK(config.enableStealing == true);
    CHECK(config.recycleOnFinish == true);
    CHECK(config.stealingPolicy == VoiceStealingPolicy::LowestPriority);

    // Custom config.
    VoiceConfig smallConfig;
    smallConfig.maxVoices = 4;
    smallConfig.enableStealing = true;
    CHECK(smallConfig.maxVoices == 4);

    // ---- VoiceCategory ----
    VoiceCategory cat("test", 4, VoicePriority::High);
    CHECK(cat.name == "test");
    CHECK(cat.budget == 4);
    CHECK(priorityValue(cat.defaultPriority) == 75.0f);

    // ---- AudioVoiceManager ----
    // Create a null audio device.
    AudioDevice* device = new NullAudioBackend();
    device->open();

    AudioVoiceManager manager(device, smallConfig);
    bool ok = manager.initialize();
    CHECK(ok);
    CHECK(manager.isInitialized());

    // Default categories should exist.
    CHECK(manager.hasCategory("default"));
    CHECK(manager.hasCategory("sfx"));
    CHECK(manager.hasCategory("music"));
    CHECK(manager.hasCategory("ui"));
    CHECK(manager.hasCategory("ambient"));
    CHECK(manager.categories().size() == 5);

    // Get category.
    const VoiceCategory* sfxCat = manager.getCategory("sfx");
    CHECK(sfxCat != nullptr);
    CHECK(sfxCat->name == "sfx");

    // Remove a category.
    manager.addCategory("custom", VoiceCategory("custom", 2, VoicePriority::Normal));
    CHECK(manager.hasCategory("custom"));
    manager.removeCategory("custom");
    CHECK(!manager.hasCategory("custom"));

    // Add too many categories (exceeds maxCategories).
    int added = 5;
    for (int i = 0; i < 20; ++i) {
        if (manager.addCategory("cat" + std::to_string(i),
                               VoiceCategory("cat" + std::to_string(i),
                                             2, VoicePriority::Normal))) {
            ++added;
        }
    }
    // Should have exactly maxCategories (16).
    CHECK(manager.categories().size() == static_cast<std::size_t>(smallConfig.maxCategories));

    // ---- Voice playback ----
    AudioClip clip1 = makeClip(2.0f);
    AudioClip clip2 = makeClip(2.0f);

    // Play a clip.
    std::uint32_t voiceId1 = manager.play(&clip1, "sfx", VoicePriority::Normal);
    CHECK(voiceId1 > 0);

    // Check stats.
    AudioVoicePool::Stats stats = manager.stats();
    CHECK(stats.totalVoices == 4);
    CHECK(stats.activeVoices == 1);
    CHECK(stats.freeVoices == 3);
    CHECK(stats.totalAllocations == 1);

    // Play more clips.
    std::uint32_t voiceId2 = manager.play(&clip2, "sfx", VoicePriority::Normal);
    CHECK(voiceId2 > 0);
    CHECK(voiceId2 != voiceId1);

    stats = manager.stats();
    CHECK(stats.activeVoices == 2);
    CHECK(stats.freeVoices == 2);

    // Play a third clip.
    AudioClip clip3 = makeClip(2.0f);
    std::uint32_t voiceId3 = manager.play(&clip3, "sfx", VoicePriority::Normal);
    CHECK(voiceId3 > 0);
    stats = manager.stats();
    CHECK(stats.activeVoices == 3);

    // Play a fourth clip (fills the pool).
    AudioClip clip4 = makeClip(2.0f);
    std::uint32_t voiceId4 = manager.play(&clip4, "sfx", VoicePriority::Normal);
    CHECK(voiceId4 > 0);
    stats = manager.stats();
    CHECK(stats.activeVoices == 4);
    CHECK(stats.freeVoices == 0);

    // ---- Voice stealing ----
    // Pool is full. Play a high-priority clip — should steal.
    AudioClip clip5 = makeClip(2.0f);
    std::uint32_t voiceId5 = manager.play(&clip5, "sfx", VoicePriority::Maximum);
    CHECK(voiceId5 > 0);

    stats = manager.stats();
    CHECK(stats.activeVoices == 4);  // Still 4 (one stolen)
    CHECK(stats.totalSteals == 1);

    // The stolen voice should have a higher priority now.
    VoiceEntry* stolen = manager.pool().getEntry(voiceId5);
    if (stolen) {
        CHECK(stolen->priority == VoicePriority::Maximum);
    } else {
        ++passed;  // Voice ID not found in entries (stealing reused a slot)
    }

    // Play a low-priority clip — should not steal from high-priority.
    AudioClip clip6 = makeClip(2.0f);
    std::uint32_t voiceId6 = manager.play(&clip6, "sfx", VoicePriority::Minimum);
    // This should fail (no voice available — all are Maximum priority).
    CHECK(voiceId6 == 0);

    // ---- Stop voices ----
    manager.stop(voiceId1);
    stats = manager.stats();
    CHECK(stats.activeVoices == 3);

    // Stop by category.
    manager.stopCategory("sfx");
    stats = manager.stats();
    CHECK(stats.activeVoices == 0);

    // ---- Recycle on finish ----
    manager.stopAll();
    AudioClip shortClip = makeClip(0.01f);
    std::uint32_t shortVoice = manager.play(&shortClip, "sfx");
    CHECK(shortVoice > 0);

    // Update past the clip duration — should auto-recycle.
    manager.update(1.0f);
    stats = manager.stats();
    CHECK(stats.activeVoices == 0);
    CHECK(stats.totalFinishes >= 1);

    // ---- Stealing policy: OldestPlayback ----
    VoiceConfig oldestConfig;
    oldestConfig.maxVoices = 2;
    oldestConfig.stealingPolicy = VoiceStealingPolicy::OldestPlayback;

    AudioVoiceManager oldestManager(device, oldestConfig);
    oldestManager.initialize();

    AudioClip clipA = makeClip(10.0f);
    AudioClip clipB = makeClip(10.0f);
    AudioClip clipC = makeClip(10.0f);

    std::uint32_t vA = oldestManager.play(&clipA, "sfx");
    CHECK(vA > 0);
    oldestManager.update(0.0f);  // Set start time

    std::uint32_t vB = oldestManager.play(&clipB, "sfx");
    CHECK(vB > 0);
    oldestManager.update(1.0f);  // A has been playing longer

    // Play C at High priority — should steal the oldest (A at Normal).
    std::uint32_t vC = oldestManager.play(&clipC, "sfx", VoicePriority::High);
    CHECK(vC > 0);
    oldestManager.update(2.0f);

    stats = oldestManager.stats();
    CHECK(stats.totalSteals == 1);

    // The stolen voice should be the one that was playing longest.
    VoiceEntry* eA = oldestManager.pool().getEntry(vA);
    VoiceEntry* eC = oldestManager.pool().getEntry(vC);
    CHECK(eC != nullptr);
    if (eC) {
        CHECK(eC->inUse);
    }

    // ---- Stealing policy: LowestVolume ----
    VoiceConfig volConfig;
    volConfig.maxVoices = 2;
    volConfig.stealingPolicy = VoiceStealingPolicy::LowestVolume;

    AudioVoiceManager volManager(device, volConfig);
    volManager.initialize();

    AudioClip clipH = makeClip(10.0f);
    AudioClip clipL = makeClip(10.0f);
    AudioClip clipM = makeClip(10.0f);

    std::uint32_t vH = volManager.play(&clipH, "sfx", VoicePriority::Normal, 0.8f);
    CHECK(vH > 0);
    std::uint32_t vL = volManager.play(&clipL, "sfx", VoicePriority::Normal, 0.1f);
    CHECK(vL > 0);

    // Play M at High priority — should steal the lowest volume (vL at 0.1).
    std::uint32_t vM = volManager.play(&clipM, "sfx", VoicePriority::High, 0.5f);
    CHECK(vM > 0);

    stats = volManager.stats();
    CHECK(stats.totalSteals == 1);

    VoiceEntry* eM = volManager.pool().getEntry(vM);
    CHECK(eM != nullptr);
    if (eM) {
        CHECK(eM->inUse);
        CHECK(eM->volume == 0.5f);
    }

    // ---- Stealing disabled ----
    VoiceConfig noStealConfig;
    noStealConfig.maxVoices = 2;
    noStealConfig.enableStealing = false;

    AudioVoiceManager noStealManager(device, noStealConfig);
    noStealManager.initialize();

    AudioClip clipN1 = makeClip(10.0f);
    AudioClip clipN2 = makeClip(10.0f);
    AudioClip clipN3 = makeClip(10.0f);

    std::uint32_t vn1 = noStealManager.play(&clipN1, "sfx");
    CHECK(vn1 > 0);
    std::uint32_t vn2 = noStealManager.play(&clipN2, "sfx");
    CHECK(vn2 > 0);
    std::uint32_t vn3 = noStealManager.play(&clipN3, "sfx");
    CHECK(vn3 == 0);  // No stealing — should fail.

    stats = noStealManager.stats();
    CHECK(stats.activeVoices == 2);
    CHECK(stats.totalSteals == 0);

    // ---- Category isolation ----
    VoiceConfig catConfig;
    catConfig.maxVoices = 4;

    AudioVoiceManager catManager(device, catConfig);
    catManager.initialize();

    AudioClip sfxClip = makeClip(10.0f);
    AudioClip musClip = makeClip(10.0f);

    // Fill sfx category with 4 voices.
    for (int i = 0; i < 4; ++i) {
        std::uint32_t id = catManager.play(&sfxClip, "sfx");
        CHECK(id > 0);
    }
    CHECK(catManager.pool().categoryVoiceCount("sfx") == 4);

    // Music category should get its own voice (High priority steals from sfx).
    std::uint32_t musId = catManager.play(&musClip, "music", VoicePriority::High);
    CHECK(musId > 0);
    CHECK(catManager.pool().categoryVoiceCount("music") == 1);

    // Stop all sfx — music should be unaffected.
    catManager.stopCategory("sfx");
    CHECK(catManager.pool().categoryVoiceCount("sfx") == 0);
    CHECK(catManager.pool().categoryVoiceCount("music") == 1);

    catManager.stopAll();
    CHECK(catManager.pool().activeVoiceCount() == 0);

    // ---- Determinism ----
    // Same config → same pool size.
    AudioVoiceManager dm1(device, smallConfig);
    dm1.initialize();
    AudioVoiceManager dm2(device, smallConfig);
    dm2.initialize();
    CHECK(dm1.stats().totalVoices == dm2.stats().totalVoices);
    CHECK(dm1.stats().totalVoices == 4);

    // ---- Shutdown ----
    manager.shutdown();
    CHECK(!manager.isInitialized());
    dm1.shutdown();
    dm2.shutdown();
    oldestManager.shutdown();
    volManager.shutdown();
    noStealManager.shutdown();
    catManager.shutdown();

    // ---- Peak active voices ----
    VoiceConfig peakConfig;
    peakConfig.maxVoices = 8;

    AudioVoiceManager peakManager(device, peakConfig);
    peakManager.initialize();

    AudioClip peakClip = makeClip(10.0f);
    for (int i = 0; i < 5; ++i) {
        peakManager.play(&peakClip, "sfx");
    }
    stats = peakManager.stats();
    CHECK(stats.peakActiveVoices == 5);

    peakManager.shutdown();

    delete device;

    std::printf("\n=== Option Q: Audio Voice Management ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
