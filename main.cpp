#include "FMEngine.h"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <thread>

int main() {
    FMEngine engine;
    engine.start();

    // A simple test object moving at a fixed speed (units per second).
    double distance = 0.0;
    const double speed = 50.0;

    while (engine.shouldRun()) {
        engine.tick();

        double delta = engine.getDeltaTime();
        distance += delta * speed;

        std::cout << "[Move] Frame " << engine.getFrameCount()
                  << " | delta: " << std::fixed << std::setprecision(4)
                  << delta << "s | moved " << distance << " units\n";

        // Simulate a frame that takes real time (here ~10 ms) to make
        // delta time visible and the test meaningful.
        std::this_thread::sleep_for(std::chrono::milliseconds(10));

        if (engine.getFrameCount() >= 5) {
            engine.stop();
        }
    }

    return 0;
}
