// ============================================================================
// FM Engine — Core: Event/Messaging System (Step 27f)
// ----------------------------------------------------------------------------
// A type-safe event dispatch and messaging system for the engine.
// Provides a publish-subscribe model where any system can emit events
// and any component can subscribe to them. This is the communication
// backbone for input events, physics events, UI events, and networking.
//
//   Event            — a typed event payload (empty base for custom events).
//   EventHandler     — a callback wrapper for handling events of a type.
//   EventDispatcher  — the central event bus: subscribe, unsubscribe,
//                      publish, and broadcast.
//
// No engine systems are modified — this is a new core-side facility.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <typeindex>
#include <typeinfo>
#include <unordered_map>
#include <vector>

#include "ecs/Entity.h"
#include "platform/Input.h"

namespace fm {

// ============================================================================
// Event — base class for all events
// ============================================================================

// Empty base class for events. Custom events inherit from this and add
// their own data members. The dispatcher uses typeid to route events
// to the correct handlers.
struct Event {
    virtual ~Event() = default;
};

// ============================================================================
// EventHandler — a callback wrapper
// ============================================================================

// A typed event handler: a callback that receives a const reference to
// a specific event type. The dispatcher stores handlers in a
// type-erased form and invokes them via static_cast.
template <typename T>
class EventHandler {
public:
    using Callback = std::function<void(const T&)>;

    explicit EventHandler(Callback cb) : callback_(std::move(cb)) {}

    void operator()(const T& event) const {
        if (callback_) callback_(event);
    }

    bool isValid() const { return static_cast<bool>(callback_); }

private:
    Callback callback_;
};

// ============================================================================
// EventDispatcher — the central event bus
// ============================================================================

// Type-safe event dispatcher. Handlers are subscribed by event type;
// publishing an event invokes all subscribed handlers for that type.
// Thread-safe for subscription/unsubscription; publishing should be
// called from the main thread (handlers may be called synchronously).
class EventDispatcher {
public:
    EventDispatcher() = default;

    // ---- Subscription ----

    // Subscribes a handler for a specific event type. Returns a token
    // that can be used to unsubscribe.
    template <typename T>
    std::size_t subscribe(std::function<void(const T&)> callback) {
        static_assert(std::is_base_of<Event, T>::value,
                      "Event type must derive from Event");
        // Type-erase: wrap the typed callback into a const Event& callback.
        auto erasure = [cb = std::move(callback)](const Event& e) mutable {
            cb(static_cast<const T&>(e));
        };
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t token = nextToken_++;
        handlers_[typeid(T)].emplace_back(token, std::move(erasure));
        return token;
    }

    // Subscribes a member function of an object for a specific event type.
    template <typename T, typename Object>
    std::size_t subscribe(Object* obj, void (Object::*method)(const T&)) {
        static_assert(std::is_base_of<Event, T>::value,
                      "Event type must derive from Event");
        auto cb = [obj, method](const T& e) { (obj->*method)(e); };
        return subscribe<T>(std::move(cb));
    }

    // Unsubscribes a handler by token. Returns true if a handler was
    // removed.
    bool unsubscribe(std::size_t token) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [type, handlers] : handlers_) {
            for (auto it = handlers.begin(); it != handlers.end(); ++it) {
                if (it->first == token) {
                    handlers.erase(it);
                    return true;
                }
            }
        }
        return false;
    }

    // Unsubscribes all handlers for a specific event type.
    template <typename T>
    void unsubscribeAll() {
        std::lock_guard<std::mutex> lock(mutex_);
        handlers_.erase(typeid(T));
    }

    // Clears all handlers for all event types.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        handlers_.clear();
    }

    // ---- Publishing ----

    // Publishes an event. All subscribed handlers for the event type
    // are invoked synchronously, in subscription order.
    template <typename T>
    void publish(const T& event) {
        static_assert(std::is_base_of<Event, T>::value,
                      "Event type must derive from Event");
        // Copy the handler list under lock, then invoke outside the lock
        // to allow handlers to subscribe/unsubscribe during dispatch.
        std::vector<std::pair<std::size_t, std::function<void(const Event&)>>> handlers;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = handlers_.find(typeid(T));
            if (it != handlers_.end()) {
                handlers = it->second;
            }
        }
        for (const auto& [token, cb] : handlers) {
            if (cb) cb(event);
        }
    }

    // Publishes a pointer to an event (useful for move-only events).
    template <typename T>
    void publishPtr(const T* event) {
        if (event) publish(*event);
    }

    // ---- Query ----

    // Returns the number of handlers subscribed for a specific event type.
    template <typename T>
    std::size_t handlerCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = handlers_.find(typeid(T));
        return it != handlers_.end() ? it->second.size() : 0;
    }

    // Returns the total number of handlers across all event types.
    std::size_t totalHandlerCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t total = 0;
        for (const auto& [type, handlers] : handlers_) {
            total += handlers.size();
        }
        return total;
    }

    // Returns the number of distinct event types with subscribers.
    std::size_t subscribedEventTypes() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return handlers_.size();
    }

private:
    // Type-erased handler storage: event type → list of (token, callback).
    // The callback is std::function<void(const Event&)> internally, but
    // we store the typed callback in the lambda and cast on dispatch.
    std::unordered_map<std::type_index,
        std::vector<std::pair<std::size_t,
        std::function<void(const Event&)>>>> handlers_;

    mutable std::mutex mutex_;
    std::size_t nextToken_ = 1;
};

// ============================================================================
// Common engine events
// ============================================================================

// Input event: a key was pressed.
struct KeyPressedEvent : public Event {
    fm::KeyCode key = fm::KeyCode::KeyA;
};

// Input event: a key was released.
struct KeyReleasedEvent : public Event {
    fm::KeyCode key = fm::KeyCode::KeyA;
};

// Input event: a mouse button was pressed.
struct MousePressedEvent : public Event {
    fm::MouseButton button = fm::MouseButton::Left;
    int x = 0;
    int y = 0;
};

// Input event: the mouse moved.
struct MouseMovedEvent : public Event {
    int x = 0;
    int y = 0;
};

// Physics event: an entity started colliding.
struct CollisionStartedEvent : public Event {
    fm::Entity entityA{};
    fm::Entity entityB{};
};

// Physics event: an entity stopped colliding.
struct CollisionEndedEvent : public Event {
    fm::Entity entityA{};
    fm::Entity entityB{};
};

// Scene event: the active scene changed.
struct SceneChangedEvent : public Event {
    std::string fromScene;
    std::string toScene;
};

// Asset event: an asset was loaded.
struct AssetLoadedEvent : public Event {
    std::string assetName;
    std::string assetType;
};

// Window event: the window was resized.
struct WindowResizedEvent : public Event {
    int width = 0;
    int height = 0;
};

// Application event: the application is shutting down.
struct ApplicationShutdownEvent : public Event {};

// Application event: a frame started.
struct FrameStartedEvent : public Event {
    double time = 0.0;       // elapsed time in seconds
    double deltaTime = 0.0;  // delta time in seconds
};

// Application event: a frame ended.
struct FrameEndedEvent : public Event {
    double frameTime = 0.0;  // frame time in seconds
};

} // namespace fm
