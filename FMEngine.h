#pragma once
#include <iostream>
#include <string>

class FMEngine {
public:
    void start() {
        isRunning = true;
        frameCount = 0;
        log("FM Engine body initialized and started.");
    }

    bool shouldRun() const {
        return isRunning;
    }

    void tick() {
        if (!isRunning) return;
        frameCount++;
        log("Engine tick -> Frame " + std::to_string(frameCount));
    }

    void stop() {
        isRunning = false;
        log("FM Engine stopped cleanly.");
    }

    int getFrameCount() const {
        return frameCount;
    }

private:
    bool isRunning = false;
    int frameCount = 0;

    void log(const std::string& message) const {
        std::cout << "[FM Log]: " << message << "\n";
    }
};
