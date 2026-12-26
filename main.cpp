#include "core/FMEngine.h"

#include <audio/Audio.h>

#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>

int main() {
    FMEngine engine;
    engine.start();

    // ---- Audio: build a short tone clip and play it (Step 21) ----
    fm::AudioClip tone("demo_tone");
    tone.setFormat(fm::AudioFormat{44100, 1});
    const int samples = 4410; // 0.1 s at 44100 Hz
    std::vector<float> pcm(samples);
    for (int i = 0; i < samples; ++i)
        pcm[i] = std::sin(2.0f * 3.14159f * 440.0f * i / 44100.0f);
    tone.setSamples(std::move(pcm));

    fm::AudioDevice* audio = engine.audio();
    fm::AudioSource* src = audio->createSource();
    if (src) {
        src->setClip(&tone);
        src->setLoop(true);
        src->setVolume(0.8f);
        src->play();
    }

    // A simple test object moving at a fixed speed (units per second).
    double distance = 0.0;
    const double speed = 50.0;

    while (engine.shouldRun()) {
        engine.tick();

        double delta = engine.getDeltaTime();
        distance += delta * speed;

        std::cout << "[Move] Frame " << engine.getFrameCount()
                  << " | delta: " << std::fixed << std::setprecision(4)
                  << delta << "s | moved " << distance << " units";
        if (src && src->isPlaying())
            std::cout << " | audio pos: " << std::setprecision(3)
                      << src->position() << "s";
        std::cout << "\n";

        // Simulate a frame that takes real time (here ~10 ms) to make
        // delta time visible and the test meaningful.
        std::this_thread::sleep_for(std::chrono::milliseconds(10));

        if (engine.getFrameCount() >= 5) {
            engine.stop();
        }
    }

    return 0;
}
