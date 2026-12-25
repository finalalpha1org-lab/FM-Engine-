// FM Engine test: RenderDoc integration (FIFE pattern) + VideoPlayer
// (FIFE movie system pattern).
#include <core/Math.h>
#include <debug/RenderDoc.h>
#include <media/VideoPlayer.h>

#include <cstdio>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testRenderDoc() {
    // Default: disabled, all marker calls are safe no-ops.
    fm::RenderDoc::setEnabled(false);
    CHECK(!fm::RenderDoc::isEnabled(), "renderdoc disabled by default");
    fm::RenderDoc::beginFrame();
    fm::RenderDoc::endFrame();
    fm::RenderDoc::beginLabel("test");
    fm::RenderDoc::endLabel();
    CHECK(!fm::RenderDoc::captureArmed(), "no capture armed by default");

    fm::RenderDoc::setEnabled(true);
    CHECK(fm::RenderDoc::isEnabled(), "renderdoc enabled");
    fm::RenderDoc::beginCapture();
    CHECK(fm::RenderDoc::captureArmed(), "capture armed");
    fm::RenderDoc::beginFrame();
    fm::RenderDoc::endFrame();
    CHECK(!fm::RenderDoc::captureArmed(), "capture disarmed after frame");
    fm::RenderDoc::setEnabled(false);
}

static void testVideoPlayer() {
    fm::VideoPlayer player;

    // Idle until loaded.
    CHECK(player.state() == fm::VideoPlayer::State::Idle, "idle initially");

    // Load via the default null backend (accepts any non-empty path).
    CHECK(player.load("/tmp/clip.mp4"), "load succeeds");
    CHECK(player.state() == fm::VideoPlayer::State::Ready, "ready after load");

    // Play / pause / stop.
    player.play();
    CHECK(player.state() == fm::VideoPlayer::State::Playing, "playing");
    player.pause();
    CHECK(player.state() == fm::VideoPlayer::State::Paused, "paused");
    player.stop();
    CHECK(player.state() == fm::VideoPlayer::State::Ready, "ready after stop");
    CHECK(player.position() == 0.0, "position reset on stop");

    // Seek with a zero duration is not clamped (duration unknown).
    player.seek(10.0);
    CHECK(player.position() == 10.0, "zero-duration seek not clamped");
    player.seek(-5.0);
    CHECK(player.position() == 0.0, "negative seek clamped to 0");

    // Playback advance + looping.
    fm::NullVideoBackend* nullBackend =
        static_cast<fm::NullVideoBackend*>(player.backend());
    nullBackend->setDuration(10.0);

    // Seek is clamped to the (now known) duration.
    player.seek(15.0);
    CHECK(player.position() == 10.0, "seek clamped to duration");
    player.seek(0.0);

    player.play();
    player.update(4.0);
    CHECK(player.position() == 4.0, "position advances");
    player.update(7.0); // would reach 11 > duration
    player.update(0.0);
    CHECK(player.position() == 11.0, "position past duration without looping");

    player.setLooping(true);
    CHECK(player.isLooping(), "looping on");
    player.seek(9.0);
    player.update(2.0); // 9 + 2 = 11 > 10 -> wraps
    CHECK(player.position() == 1.0, "looping wraps to start");

    // Failed load.
    fm::VideoPlayer failing;
    CHECK(!failing.load(""), "empty path fails to load");
    CHECK(failing.state() == fm::VideoPlayer::State::Failed, "failed state");
}

int main() {
    testRenderDoc();
    testVideoPlayer();
    std::printf("\nRenderDoc + VideoPlayer test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
