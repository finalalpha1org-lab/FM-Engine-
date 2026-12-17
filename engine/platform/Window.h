#pragma once
#include <string>

// FM Engine platform window interface.
//
// The engine talks to windows only through this abstract interface.
// Concrete backends (native PC window, Web window, ...) implement it,
// and the engine code never depends on any specific backend.

namespace fm {

class Window {
public:
    virtual ~Window() = default;

    // Creates the window with the given size (in pixels) and title,
    // and shows it. Returns true on success, false on failure.
    virtual bool create(int width, int height, const std::string& title) = 0;

    // Destroys the window and releases any backend resources.
    virtual void destroy() = 0;

    // Whether the window is still open. Becomes false after destroy()
    // or when the user closes the window.
    virtual bool isOpen() const = 0;

    // Processes pending OS events (user input, resize, close, ...).
    virtual void pollEvents() = 0;

    // Current window size in pixels.
    virtual int getWidth() const = 0;
    virtual int getHeight() const = 0;
};

} // namespace fm
