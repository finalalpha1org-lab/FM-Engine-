#include <iostream>

int main() {
    std::cout << "FM Engine starting...\n";

    bool isRunning = true;
    int frameCount = 0;

    while (isRunning) {
        frameCount++;
        std::cout << "Frame: " << frameCount << "\n";

        if (frameCount >= 5) {
            isRunning = false;
        }
    }

    std::cout << "FM Engine stopped.\n";
    return 0;
}
