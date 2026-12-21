// ============================================================================
// FM Engine — Audio Mixer Test (Step 27j)
// ----------------------------------------------------------------------------
// Tests the AudioMixer and AudioBus: bus creation, source routing,
// gain computation (volume/mute/solo chains), presets, and snapshots.
// ============================================================================

#include "audio/AudioMixer.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// Helper: create a null-backend source for testing.
static fm::NullAudioBackend g_device;

static fm::AudioSource* makeSource(float volume = 1.0f) {
    if (!g_device.isOpen()) g_device.open();
    auto* src = g_device.createSource();
    src->setVolume(volume);
    return src;
}

// ---- Bus creation ----

static void test_master_bus() {
    SECTION("Mixer: Master Bus");
    fm::AudioMixer mixer;
    CHECK(mixer.masterBusId() != fm::AudioMixer::InvalidBusId, "Master bus has valid ID");
    CHECK(mixer.hasBus(mixer.masterBusId()), "Master bus exists");
    CHECK(mixer.busCount() == 1, "1 bus initially (master)");

    auto* master = mixer.getBus(mixer.masterBusId());
    CHECK(master != nullptr, "Master bus accessible");
    CHECK(master->name() == "Master", "Master bus name");
}

static void test_create_bus() {
    SECTION("Mixer: Create Bus");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");
    CHECK(sfx != fm::AudioMixer::InvalidBusId, "createBus returns valid ID");
    CHECK(mixer.hasBus(sfx), "New bus exists");
    CHECK(mixer.busCount() == 2, "2 buses after create");

    // Duplicate name should fail.
    std::uint32_t dup = mixer.createBus("SFX");
    CHECK(dup == fm::AudioMixer::InvalidBusId, "Duplicate name fails");
}

static void test_create_child_bus() {
    SECTION("Mixer: Create Child Bus");
    fm::AudioMixer mixer;
    std::uint32_t master = mixer.masterBusId();
    std::uint32_t music = mixer.createChildBus(master, "Music");
    CHECK(music != fm::AudioMixer::InvalidBusId, "Child bus created");

    auto* child = mixer.getBus(music);
    CHECK(child != nullptr, "Child bus accessible");
    CHECK(child->parent() != nullptr, "Child has parent");
    CHECK(child->parent()->id() == master, "Parent is master");

    // Invalid parent should fail.
    std::uint32_t bad = mixer.createChildBus(9999, "Bad");
    CHECK(bad == fm::AudioMixer::InvalidBusId, "Invalid parent fails");
}

static void test_get_bus() {
    SECTION("Mixer: Get Bus");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");

    auto* byId = mixer.getBus(sfx);
    CHECK(byId != nullptr, "getBus by ID works");
    CHECK(byId->name() == "SFX", "Bus name matches");

    auto* byName = mixer.getBusByName("SFX");
    CHECK(byName != nullptr, "getBusByName works");

    CHECK(mixer.getBus(9999) == nullptr, "getBus invalid ID returns nullptr");
    CHECK(mixer.getBusByName("nonexistent") == nullptr, "getBusByName missing returns nullptr");
}

static void test_bus_names() {
    SECTION("Mixer: Bus Names");
    fm::AudioMixer mixer;
    mixer.createBus("SFX");
    mixer.createBus("Voice");
    mixer.createBus("Ambient");

    auto names = mixer.busNames();
    CHECK(names.size() == 4, "4 bus names (3 + master)");
    bool hasMaster = false, hasSFX = false, hasVoice = false, hasAmbient = false;
    for (const auto& n : names) {
        if (n == "Master") hasMaster = true;
        if (n == "SFX") hasSFX = true;
        if (n == "Voice") hasVoice = true;
        if (n == "Ambient") hasAmbient = true;
    }
    CHECK(hasMaster && hasSFX && hasVoice && hasAmbient, "All names present");
}

// ---- Source routing ----

static void test_assign_source() {
    SECTION("Mixer: Assign Source");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");

    auto* src = makeSource();
    bool ok = mixer.assignSource(src, sfx);
    CHECK(ok, "assignSource succeeds");
    CHECK(mixer.sourceBusId(src) == sfx, "Source assigned to correct bus");

    auto* bus = mixer.getBus(sfx);
    CHECK(bus->sourceCount() == 1, "Bus has 1 source");
}

static void test_assign_source_invalid_bus() {
    SECTION("Mixer: Assign Source Invalid Bus");
    fm::AudioMixer mixer;
    auto* src = makeSource();
    bool ok = mixer.assignSource(src, 9999);
    CHECK(!ok, "assignSource to invalid bus fails");
    CHECK(mixer.sourceBusId(src) == fm::AudioMixer::InvalidBusId, "Source not assigned");
}

static void test_reassign_source() {
    SECTION("Mixer: Reassign Source");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");
    std::uint32_t music = mixer.createBus("Music");

    auto* src = makeSource();
    mixer.assignSource(src, sfx);
    CHECK(mixer.sourceBusId(src) == sfx, "Source on SFX");

    mixer.assignSource(src, music);
    CHECK(mixer.sourceBusId(src) == music, "Source moved to Music");

    auto* sfxBus = mixer.getBus(sfx);
    auto* musicBus = mixer.getBus(music);
    CHECK(sfxBus->sourceCount() == 0, "SFX bus has 0 sources after move");
    CHECK(musicBus->sourceCount() == 1, "Music bus has 1 source after move");
}

static void test_unassign_source() {
    SECTION("Mixer: Unassign Source");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");

    auto* src = makeSource();
    mixer.assignSource(src, sfx);
    CHECK(mixer.unassignSource(src), "unassignSource succeeds");
    CHECK(mixer.sourceBusId(src) == fm::AudioMixer::InvalidBusId, "Source unassigned");

    auto* bus = mixer.getBus(sfx);
    CHECK(bus->sourceCount() == 0, "Bus has 0 sources after unassign");
}

// ---- Gain computation ----

static void test_bus_gain_default() {
    SECTION("Mixer: Bus Gain Default");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");

    // Default: volume=1, no mute, no solo → gain = 1.
    CHECK(std::fabs(mixer.busGain(sfx) - 1.0f) < 0.001f, "Default bus gain = 1.0");
}

static void test_bus_gain_volume() {
    SECTION("Mixer: Bus Gain Volume");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");

    auto* bus = mixer.getBus(sfx);
    bus->setVolume(0.5f);
    CHECK(std::fabs(mixer.busGain(sfx) - 0.5f) < 0.001f, "Volume 0.5 → gain 0.5");

    bus->setVolume(0.25f);
    CHECK(std::fabs(mixer.busGain(sfx) - 0.25f) < 0.001f, "Volume 0.25 → gain 0.25");
}

static void test_bus_gain_mute() {
    SECTION("Mixer: Bus Gain Mute");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");

    auto* bus = mixer.getBus(sfx);
    bus->setMute(true);
    CHECK(mixer.busGain(sfx) == 0.0f, "Muted bus gain = 0");

    bus->setMute(false);
    CHECK(std::fabs(mixer.busGain(sfx) - 1.0f) < 0.001f, "Unmuted bus gain = 1.0");
}

static void test_bus_gain_solo() {
    SECTION("Mixer: Bus Gain Solo");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");
    std::uint32_t music = mixer.createBus("Music");

    auto* sfxBus = mixer.getBus(sfx);
    auto* musicBus = mixer.getBus(music);

    // Solo SFX: SFX gain should be 1, Music gain should be 0.
    sfxBus->setSolo(true);
    CHECK(std::fabs(mixer.busGain(sfx) - 1.0f) < 0.001f, "Soloed SFX gain = 1.0");
    CHECK(mixer.busGain(music) == 0.0f, "Non-soloed Music gain = 0 (silenced by solo)");

    sfxBus->setSolo(false);
    CHECK(std::fabs(mixer.busGain(music) - 1.0f) < 0.001f, "Music gain restored after solo cleared");
}

static void test_bus_gain_parent_chain() {
    SECTION("Mixer: Bus Gain Parent Chain");
    fm::AudioMixer mixer;
    std::uint32_t master = mixer.masterBusId();
    std::uint32_t music = mixer.createChildBus(master, "Music");
    std::uint32_t game = mixer.createChildBus(music, "GameMusic");

    // All at volume 1.0 → gain = 1.0.
    CHECK(std::fabs(mixer.busGain(game) - 1.0f) < 0.001f, "Deep chain gain = 1.0");

    // Set parent volume to 0.5 → child gain = 0.5.
    mixer.getBus(music)->setVolume(0.5f);
    CHECK(std::fabs(mixer.busGain(game) - 0.5f) < 0.001f, "Parent volume affects child");

    // Set grandparent volume to 0.5 → child gain = 0.25.
    mixer.getBus(master)->setVolume(0.5f);
    CHECK(std::fabs(mixer.busGain(game) - 0.25f) < 0.001f, "Grandparent volume affects child");

    // Mute parent → child gain = 0.
    mixer.getBus(music)->setMute(true);
    CHECK(mixer.busGain(game) == 0.0f, "Parent mute silences child");
}

static void test_source_gain() {
    SECTION("Mixer: Source Gain");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");

    auto* src = makeSource(0.8f);
    mixer.assignSource(src, sfx);

    // Source volume 0.8, bus volume 1.0 → gain = 0.8.
    CHECK(std::fabs(mixer.sourceGain(src) - 0.8f) < 0.001f, "Source gain = 0.8");

    // Set bus volume to 0.5 → gain = 0.4.
    mixer.getBus(sfx)->setVolume(0.5f);
    CHECK(std::fabs(mixer.sourceGain(src) - 0.4f) < 0.001f, "Source gain = 0.4 after bus volume");

    // Mute bus → gain = 0.
    mixer.getBus(sfx)->setMute(true);
    CHECK(mixer.sourceGain(src) == 0.0f, "Source gain = 0 when bus muted");

    // Unmute, set source volume to 1.0 → gain = 1.0 * 0.5 = 0.5.
    mixer.getBus(sfx)->setMute(false);
    src->setVolume(1.0f);
    CHECK(std::fabs(mixer.sourceGain(src) - 0.5f) < 0.001f, "Source gain = 0.5 after unmute");
}

static void test_source_gain_unassigned() {
    SECTION("Mixer: Source Gain Unassigned");
    fm::AudioMixer mixer;
    auto* src = makeSource();
    CHECK(mixer.sourceGain(src) == 0.0f, "Unassigned source gain = 0");
}

static void test_source_gain_solo() {
    SECTION("Mixer: Source Gain Solo");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");
    std::uint32_t music = mixer.createBus("Music");

    auto* sfxSrc = makeSource(1.0f);
    auto* musicSrc = makeSource(1.0f);
    mixer.assignSource(sfxSrc, sfx);
    mixer.assignSource(musicSrc, music);

    // Solo SFX → sfx source gain = 1, music source gain = 0.
    mixer.getBus(sfx)->setSolo(true);
    CHECK(std::fabs(mixer.sourceGain(sfxSrc) - 1.0f) < 0.001f, "Soloed source gain = 1.0");
    CHECK(mixer.sourceGain(musicSrc) == 0.0f, "Non-soloed source gain = 0");

    mixer.getBus(sfx)->setSolo(false);
    CHECK(std::fabs(mixer.sourceGain(musicSrc) - 1.0f) < 0.001f, "Music source gain restored");
}

// ---- Apply gains ----

static void test_apply_source_gain() {
    SECTION("Mixer: Apply Source Gain");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");

    auto* src = makeSource(0.8f);
    mixer.assignSource(src, sfx);
    mixer.getBus(sfx)->setVolume(0.5f);

    float gain = mixer.applySourceGain(src);
    CHECK(std::fabs(gain - 0.4f) < 0.001f, "applySourceGain returns 0.4");
}

static void test_apply_all_gains() {
    SECTION("Mixer: Apply All Gains");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");
    std::uint32_t music = mixer.createBus("Music");

    auto* sfxSrc = makeSource(0.8f);
    auto* musicSrc = makeSource(0.5f);
    mixer.assignSource(sfxSrc, sfx);
    mixer.assignSource(musicSrc, music);

    mixer.getBus(sfx)->setVolume(0.5f);
    mixer.getBus(music)->setVolume(0.8f);

    mixer.applyAllGains();

    // Verify gains are still correctly computed.
    CHECK(std::fabs(mixer.sourceGain(sfxSrc) - 0.4f) < 0.001f, "SFX gain after applyAll");
    CHECK(std::fabs(mixer.sourceGain(musicSrc) - 0.4f) < 0.001f, "Music gain after applyAll");
}

// ---- Destroy ----

static void test_destroy_bus() {
    SECTION("Mixer: Destroy Bus");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");
    std::uint32_t music = mixer.createBus("Music");

    auto* src = makeSource();
    mixer.assignSource(src, sfx);

    CHECK(mixer.destroyBus(sfx), "destroyBus succeeds");
    CHECK(!mixer.hasBus(sfx), "SFX bus destroyed");
    CHECK(mixer.hasBus(music), "Music bus still exists");
    CHECK(mixer.sourceBusId(src) == fm::AudioMixer::InvalidBusId, "Source unassigned after destroy");

    // Cannot destroy master.
    CHECK(!mixer.destroyBus(mixer.masterBusId()), "Cannot destroy master bus");

    // Destroy nonexistent.
    CHECK(!mixer.destroyBus(9999), "Destroy nonexistent fails");
}

static void test_destroy_all() {
    SECTION("Mixer: Destroy All");
    fm::AudioMixer mixer;
    mixer.createBus("SFX");
    mixer.createBus("Music");
    mixer.createBus("Voice");

    CHECK(mixer.busCount() == 4, "4 buses before destroyAll");
    mixer.destroyAll();
    CHECK(mixer.busCount() == 1, "1 bus (master) after destroyAll");
}

// ---- Presets ----

static void test_preset_save_load() {
    SECTION("Mixer: Preset Save/Load");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");
    mixer.getBus(sfx)->setVolume(0.7f);
    mixer.getBus(sfx)->setMute(false);

    std::uint32_t presetId = mixer.savePreset("GamePreset");
    CHECK(presetId != 0, "savePreset returns valid ID");
    CHECK(mixer.presetCount() == 1, "1 preset saved");
    CHECK(mixer.presetName(presetId) == "GamePreset", "Preset name correct");

    // Modify bus state.
    mixer.getBus(sfx)->setVolume(0.3f);
    mixer.getBus(sfx)->setMute(true);

    // Restore preset.
    bool ok = mixer.loadPreset(presetId);
    CHECK(ok, "loadPreset succeeds");
    CHECK(std::fabs(mixer.getBus(sfx)->volume() - 0.7f) < 0.001f, "Volume restored from preset");
    CHECK(!mixer.getBus(sfx)->muted(), "Mute restored from preset");
}

static void test_preset_multiple() {
    SECTION("Mixer: Multiple Presets");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");

    std::uint32_t p1 = mixer.savePreset("Preset1");
    mixer.getBus(sfx)->setVolume(0.3f);
    std::uint32_t p2 = mixer.savePreset("Preset2");

    CHECK(mixer.presetCount() == 2, "2 presets");

    auto names = mixer.presetNames();
    CHECK(names.size() == 2, "2 preset names");
    bool has1 = false, has2 = false;
    for (const auto& n : names) {
        if (n == "Preset1") has1 = true;
        if (n == "Preset2") has2 = true;
    }
    CHECK(has1 && has2, "Both preset names present");

    // Load Preset1.
    mixer.loadPreset(p1);
    CHECK(std::fabs(mixer.getBus(sfx)->volume() - 1.0f) < 0.001f, "Preset1 volume = 1.0");

    // Load Preset2.
    mixer.loadPreset(p2);
    CHECK(std::fabs(mixer.getBus(sfx)->volume() - 0.3f) < 0.001f, "Preset2 volume = 0.3");
}

static void test_preset_delete() {
    SECTION("Mixer: Delete Preset");
    fm::AudioMixer mixer;
    std::uint32_t p1 = mixer.savePreset("P1");

    CHECK(mixer.deletePreset(p1), "deletePreset succeeds");
    CHECK(mixer.presetCount() == 0, "0 presets after delete");
    CHECK(!mixer.deletePreset(p1), "Delete already-deleted preset fails");
}

static void test_preset_load_invalid() {
    SECTION("Mixer: Load Preset Invalid");
    fm::AudioMixer mixer;
    CHECK(!mixer.loadPreset(9999), "loadPreset invalid ID fails");
}

// ---- Snapshots ----

static void test_snapshot() {
    SECTION("Mixer: Snapshot");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");
    std::uint32_t music = mixer.createBus("Music");

    mixer.getBus(sfx)->setVolume(0.6f);
    mixer.getBus(music)->setVolume(0.8f);

    std::uint32_t snap = mixer.saveSnapshot();
    CHECK(snap != 0, "saveSnapshot returns valid ID");
    CHECK(mixer.snapshotCount() == 1, "1 snapshot saved");

    // Modify state.
    mixer.getBus(sfx)->setVolume(0.2f);
    mixer.getBus(music)->setMute(true);

    // Restore snapshot.
    bool ok = mixer.restoreSnapshot(snap);
    CHECK(ok, "restoreSnapshot succeeds");
    CHECK(std::fabs(mixer.getBus(sfx)->volume() - 0.6f) < 0.001f, "SFX volume restored");
    CHECK(std::fabs(mixer.getBus(music)->volume() - 0.8f) < 0.001f, "Music volume restored");
    CHECK(!mixer.getBus(music)->muted(), "Music mute restored");
}

static void test_snapshot_invalid() {
    SECTION("Mixer: Snapshot Invalid");
    fm::AudioMixer mixer;
    CHECK(!mixer.restoreSnapshot(9999), "restoreSnapshot invalid ID fails");
}

static void test_snapshot_multiple() {
    SECTION("Mixer: Multiple Snapshots");
    fm::AudioMixer mixer;
    std::uint32_t sfx = mixer.createBus("SFX");

    std::uint32_t s1 = mixer.saveSnapshot();
    mixer.getBus(sfx)->setVolume(0.3f);
    std::uint32_t s2 = mixer.saveSnapshot();

    CHECK(mixer.snapshotCount() == 2, "2 snapshots");

    mixer.restoreSnapshot(s1);
    CHECK(std::fabs(mixer.getBus(sfx)->volume() - 1.0f) < 0.001f, "Snapshot1 volume = 1.0");

    mixer.restoreSnapshot(s2);
    CHECK(std::fabs(mixer.getBus(sfx)->volume() - 0.3f) < 0.001f, "Snapshot2 volume = 0.3");
}

// ---- Integration ----

static void test_integration_full() {
    SECTION("Mixer: Full Integration");
    fm::AudioMixer mixer;
    std::uint32_t master = mixer.masterBusId();
    std::uint32_t music = mixer.createChildBus(master, "Music");
    std::uint32_t sfx = mixer.createChildBus(master, "SFX");
    std::uint32_t voice = mixer.createChildBus(master, "Voice");

    // Set up sources.
    auto* song = makeSource(1.0f);
    auto* explosion = makeSource(0.9f);
    auto* dialogue = makeSource(0.8f);
    mixer.assignSource(song, music);
    mixer.assignSource(explosion, sfx);
    mixer.assignSource(dialogue, voice);

    // Set bus volumes.
    mixer.getBus(music)->setVolume(0.8f);
    mixer.getBus(sfx)->setVolume(0.7f);
    mixer.getBus(voice)->setVolume(0.9f);

    // Verify gains.
    CHECK(std::fabs(mixer.sourceGain(song) - 0.8f) < 0.001f, "Song gain = 0.8");
    CHECK(std::fabs(mixer.sourceGain(explosion) - 0.63f) < 0.001f, "Explosion gain = 0.63");
    CHECK(std::fabs(mixer.sourceGain(dialogue) - 0.72f) < 0.001f, "Dialogue gain = 0.72");

    // Solo SFX: only explosion heard.
    mixer.getBus(sfx)->setSolo(true);
    CHECK(std::fabs(mixer.sourceGain(explosion) - 0.63f) < 0.001f, "Explosion gain = 0.63 (solo: bus vol 0.7 * src 0.9)");
    CHECK(mixer.sourceGain(song) == 0.0f, "Song gain = 0 (soloed out)");
    CHECK(mixer.sourceGain(dialogue) == 0.0f, "Dialogue gain = 0 (soloed out)");

    // Clear solo.
    mixer.getBus(sfx)->setSolo(false);
    CHECK(std::fabs(mixer.sourceGain(song) - 0.8f) < 0.001f, "Song gain restored");

    // Mute master: everything silent.
    mixer.getBus(master)->setMute(true);
    CHECK(mixer.sourceGain(song) == 0.0f, "Song silent after master mute");
    CHECK(mixer.sourceGain(explosion) == 0.0f, "Explosion silent after master mute");
    CHECK(mixer.sourceGain(dialogue) == 0.0f, "Dialogue silent after master mute");
}

int main() {
    std::printf("=== Audio Mixer Step 27j ===\n");

    test_master_bus();
    test_create_bus();
    test_create_child_bus();
    test_get_bus();
    test_bus_names();
    test_assign_source();
    test_assign_source_invalid_bus();
    test_reassign_source();
    test_unassign_source();
    test_bus_gain_default();
    test_bus_gain_volume();
    test_bus_gain_mute();
    test_bus_gain_solo();
    test_bus_gain_parent_chain();
    test_source_gain();
    test_source_gain_unassigned();
    test_source_gain_solo();
    test_apply_source_gain();
    test_apply_all_gains();
    test_destroy_bus();
    test_destroy_all();
    test_preset_save_load();
    test_preset_multiple();
    test_preset_delete();
    test_preset_load_invalid();
    test_snapshot();
    test_snapshot_invalid();
    test_snapshot_multiple();
    test_integration_full();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
