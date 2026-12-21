// ============================================================================
// FM Engine — ScriptServer: Script Runtime Bridge (Step 28c)
// ----------------------------------------------------------------------------
// A script runtime that bridges the engine's ClassDB with script code:
//   - ScriptClass: a script-defined class with methods, properties, and
//     lifecycle hooks (init, update, destroy) registered in ClassDB
//   - ScriptInstance: a runtime instance of a script class, wrapping an
//     Object and dispatching method calls / property access to the
//     script's registered handlers
//   - ScriptServer: global manager for script classes, instances, and
//     the runtime script execution lifecycle
//   - ScriptMethod: a named callable bound to a script function
//   - ScriptProperty: a named property with getter/setter callbacks
//
// Design (ported from Godot ScriptServer concepts, MIT):
//   * Scripts register their class with ClassDB, then register methods
//     and properties via ScriptServer.
//   * ScriptInstance wraps a ClassDB Object and dispatches calls through
//     the registered method/property handlers.
//   * The server drives lifecycle hooks: onInit, onUpdate(dt), onDestroy.
//   * Multiple instances of the same script class are supported.
//   * Scripts can be "hot-reloaded" — the server tracks registration
//     state and can clear and re-register without restarting the engine.
// ============================================================================
#pragma once

#include "scripting/ClassDB.h"

#include <any>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

class ScriptInstance;

// ============================================================================
// ScriptMethod — a method registered on a script class
// ============================================================================

struct ScriptMethod {
    std::string name;
    std::function<std::any(ScriptInstance&, std::vector<std::any>)> invoke;

    ScriptMethod(std::string n,
                 std::function<std::any(ScriptInstance&, std::vector<std::any>)> fn)
        : name(std::move(n)), invoke(std::move(fn)) {}
};

// ============================================================================
// ScriptProperty — a property registered on a script class
// ============================================================================

struct ScriptProperty {
    std::string name;
    std::type_index type;
    std::function<std::any(ScriptInstance&)> getter;
    std::function<void(ScriptInstance&, std::any)> setter;

    ScriptProperty(std::string n, std::type_index t,
                   std::function<std::any(ScriptInstance&)> g,
                   std::function<void(ScriptInstance&, std::any)> s)
        : name(std::move(n)), type(t), getter(std::move(g)), setter(std::move(s)) {}
};

// ============================================================================
// ScriptClass — metadata for a registered script class
// ============================================================================

struct ScriptClass {
    std::string name;
    std::string baseClass;  // base class in ClassDB
    std::vector<ScriptMethod> methods;
    std::vector<ScriptProperty> properties;

    // Find a method by name
    const ScriptMethod* findMethod(const std::string& name) const {
        for (const auto& m : methods) {
            if (m.name == name) return &m;
        }
        return nullptr;
    }

    // Find a property by name
    const ScriptProperty* findProperty(const std::string& name) const {
        for (const auto& p : properties) {
            if (p.name == name) return &p;
        }
        return nullptr;
    }

    // Lifecycle hooks
    std::function<void(ScriptInstance&)> onInit;
    std::function<void(ScriptInstance&, float)> onUpdate;
    std::function<void(ScriptInstance&)> onDestroy;
};

// ============================================================================
// ScriptInstance — a runtime instance of a script class
// ============================================================================

class ScriptInstance {
public:
    ScriptInstance(std::string className, Object* object);

    ~ScriptInstance();

    // The underlying ClassDB object
    Object* getObject() const { return object_; }

    // The script class name
    const std::string& getClassName() const { return className_; }

    // Call a method on the instance by name
    std::any callMethod(const std::string& name, std::vector<std::any> args = {});

    // Check if the instance has a method
    bool hasMethod(const std::string& name) const;

    // Get a property value
    std::any getProperty(const std::string& name);

    // Set a property value
    void setProperty(const std::string& name, std::any value);

    // Check if the instance has a property
    bool hasProperty(const std::string& name) const;

    // Get the property type
    std::type_index getPropertyType(const std::string& name) const;

    // Call a lifecycle hook (delegated to the ScriptServer)
    void init();
    void update(float dt);
    void destroy();

private:
    std::string className_;
    Object* object_;  // non-owned pointer to ClassDB object
};

// ============================================================================
// ScriptServer — global script runtime manager
// ============================================================================

class ScriptServer {
public:
    // Get the global singleton
    static ScriptServer& getInstance();

    // Register a script class in ClassDB and the script server.
    // Returns the script class name.
    std::string registerScriptClass(
        const std::string& name,
        const std::string& baseClass,
        std::function<Object*()> constructor);

    // Register a script class without instantiation (abstract).
    void registerAbstractScriptClass(
        const std::string& name,
        const std::string& baseClass);

    // Register a method on a script class
    void registerMethod(const std::string& className,
                        const std::string& methodName,
                        std::function<std::any(ScriptInstance&, std::vector<std::any>)> invoke);

    // Register a property on a script class
    void registerProperty(const std::string& className,
                          const std::string& propName,
                          std::type_index type,
                          std::function<std::any(ScriptInstance&)> getter,
                          std::function<void(ScriptInstance&, std::any)> setter);

    // Register lifecycle hooks
    void registerOnInit(const std::string& className,
                        std::function<void(ScriptInstance&)> fn);
    void registerOnUpdate(const std::string& className,
                          std::function<void(ScriptInstance&, float)> fn);
    void registerOnDestroy(const std::string& className,
                           std::function<void(ScriptInstance&)> fn);

    // Create a script instance from a ClassDB object
    ScriptInstance* createInstance(Object* object);

    // Create a script instance by class name (also instantiates the object)
    ScriptInstance* createInstanceByName(const std::string& className);

    // Destroy a script instance (calls onDestroy, then deletes)
    void destroyInstance(ScriptInstance* instance);

    // Check if a script class is registered
    bool hasScriptClass(const std::string& className) const;

    // Get script class metadata
    const ScriptClass* getScriptClass(const std::string& className) const;

    // Get all registered script class names (sorted)
    std::vector<std::string> getScriptClassNames() const;

    // Get the number of script classes
    size_t scriptClassCount() const { return classes_.size(); }

    // Get the number of active instances
    size_t instanceCount() const { return instances_.size(); }

    // Update all active instances (calls onUpdate on each)
    void updateAll(float dt);

    // Call onInit on all active instances
    void initAll();

    // Call onDestroy on all active instances and clear
    void destroyAll();

    // Remove a script class (does not destroy instances)
    void unregisterScriptClass(const std::string& className);

    // Clear all script classes and destroy all instances
    void clear();

    // Integrate with ClassDB: for a given object, find its script class
    // and dispatch a method call. Returns true if the method was found
    // and called.
    bool callObjectMethod(Object& object, const std::string& methodName,
                          std::vector<std::any> args = {});

    // Get/set a property on an object via the script system
    std::any getObjectProperty(Object& object, const std::string& propName);
    void setObjectProperty(Object& object, const std::string& propName, std::any value);

private:
    ScriptServer() = default;

    std::unordered_map<std::string, ScriptClass> classes_;
    std::unordered_map<ScriptInstance*, std::string> instances_;
};

} // namespace fm
