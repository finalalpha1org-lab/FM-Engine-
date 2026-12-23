#pragma once
// FM Engine — Typed serialization.
//
// Mirrors Esoterica's serialization system (BobbyAnguelov/Esoterica,
// MIT — "reflection, serialization, resource management ... boilerplate
// systems"). Esoterica provides typed serialization as a core service so
// engines can save/load and ship data without hand-writing marshalling.
//
// FM Engine adaptation:
//   - Registration-based typed serialization: each type registers a
//     read/write pair (serializer functions), and the engine serializes
//     any registered type to fm::JSONValue and back. Unregistered types
//     fail safely (serialize returns a null JSONValue, deserialize false).

#include "core/JSON.h"

#include <functional>
#include <typeindex>
#include <unordered_map>
#include <utility>

namespace fm {

class TypedSerializer {
public:
    using ReadFn = std::function<bool(const JSONValue&, void*)>;
    using WriteFn = std::function<JSONValue(const void*)>;

    // Registers the read/write pair for type T.
    template <typename T>
    void registerType(ReadFn p_read, WriteFn p_write) {
        registry_[std::type_index(typeid(T))] = {std::move(p_read), std::move(p_write)};
    }

    bool isRegistered(std::type_index p_type) const {
        return registry_.find(p_type) != registry_.end();
    }

    // Serializes a registered value. Returns a null JSONValue when the
    // type is not registered.
    template <typename T>
    JSONValue serialize(const T& p_value) const {
        auto it = registry_.find(std::type_index(typeid(T)));
        if (it == registry_.end()) {
            return JSONValue();
        }
        return it->second.second(&p_value);
    }

    // Deserializes into p_value. Returns false when the type is not
    // registered or the JSON does not match.
    template <typename T>
    bool deserialize(const JSONValue& p_json, T& p_value) const {
        auto it = registry_.find(std::type_index(typeid(T)));
        if (it == registry_.end()) {
            return false;
        }
        return it->second.first(p_json, &p_value);
    }

    // Convenience: a small struct holding both directions for one type.
    // T must be given explicitly: makePair<T>(readFn, writeFn).
    template <typename T, typename ReadFnT, typename WriteFnT>
    static std::pair<ReadFn, WriteFn> makePair(ReadFnT p_read,
                                               WriteFnT p_write) {
        return {
            [p_read](const JSONValue& json, void* out) {
                return p_read(json, *static_cast<T*>(out));
            },
            [p_write](const void* in) {
                return p_write(*static_cast<const T*>(in));
            }
        };
    }

private:
    std::unordered_map<std::type_index, std::pair<ReadFn, WriteFn>> registry_;
};

} // namespace fm
