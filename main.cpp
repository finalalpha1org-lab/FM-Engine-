#include "FMEngine.h"

int main() {
    FMEngine engine;
    engine.start();

    while (engine.shouldRun()) {
        engine.tick();

        if (engine.getFrameCount() >= 5) {
            engine.stop();
        }
    }

    return 0;
}
