// ============================================================================
// FM Engine — ScriptServer Implementation (Step 28c)
// ============================================================================

#include "ScriptServer.h"

#include <algorithm>
#include <iostream>

namespace fm {

// ============================================================================
// ScriptInstance
// ============================================================================

ScriptInstance::ScriptInstance(std::string className, Object* object)
    : className_(std::move(className)), object_(object) {}

ScriptInstance::~ScriptInstance() = default;

bool ScriptInstance::hasMethod(const std::string& name) const {
    ScriptServer& server = ScriptServer::getInstance();
    const ScriptClass* cls = server.getScriptClass(className_);
    return cls && cls->findMethod(name);
}

std::any ScriptInstance::callMethod(const std::string& name, std::vector<std::any> args) {
    ScriptServer& server = ScriptServer::getInstance();
    const ScriptClass* cls = server.getScriptClass(className_);
    if (!cls) {
        std::cerr << "ScriptServer: Script class '" << className_ << "' not registered\n";
        throw std::runtime_error("Script class not registered: " + className_);
    }
    const ScriptMethod* method = cls->findMethod(name);
    if (!method) {
        std::cerr << "ScriptServer: Method '" << name << "' not found on script '" << className_ << "'\n";
        throw std::runtime_error("Method not found: " + name + " on " + className_);
    }
    return method->invoke(*this, std::move(args));
}

bool ScriptInstance::hasProperty(const std::string& name) const {
    ScriptServer& server = ScriptServer::getInstance();
    const ScriptClass* cls = server.getScriptClass(className_);
    return cls && cls->findProperty(name);
}

std::any ScriptInstance::getProperty(const std::string& name) {
    ScriptServer& server = ScriptServer::getInstance();
    const ScriptClass* cls = server.getScriptClass(className_);
    if (!cls) {
        std::cerr << "ScriptServer: Script class '" << className_ << "' not registered\n";
        throw std::runtime_error("Script class not registered: " + className_);
    }
    const ScriptProperty* prop = cls->findProperty(name);
    if (!prop) {
        std::cerr << "ScriptServer: Property '" << name << "' not found on script '" << className_ << "'\n";
        throw std::runtime_error("Property not found: " + name + " on " + className_);
    }
    return prop->getter(*this);
}

void ScriptInstance::setProperty(const std::string& name, std::any value) {
    ScriptServer& server = ScriptServer::getInstance();
    const ScriptClass* cls = server.getScriptClass(className_);
    if (!cls) {
        std::cerr << "ScriptServer: Script class '" << className_ << "' not registered\n";
        throw std::runtime_error("Script class not registered: " + className_);
    }
    const ScriptProperty* prop = cls->findProperty(name);
    if (!prop) {
        std::cerr << "ScriptServer: Property '" << name << "' not found on script '" << className_ << "'\n";
        throw std::runtime_error("Property not found: " + name + " on " + className_);
    }
    prop->setter(*this, std::move(value));
}

std::type_index ScriptInstance::getPropertyType(const std::string& name) const {
    ScriptServer& server = ScriptServer::getInstance();
    const ScriptClass* cls = server.getScriptClass(className_);
    if (!cls) {
        std::cerr << "ScriptServer: Script class '" << className_ << "' not registered\n";
        throw std::runtime_error("Script class not registered: " + className_);
    }
    const ScriptProperty* prop = cls->findProperty(name);
    if (!prop) {
        std::cerr << "ScriptServer: Property '" << name << "' not found on script '" << className_ << "'\n";
        throw std::runtime_error("Property not found: " + name + " on " + className_);
    }
    return prop->type;
}

void ScriptInstance::init() {
    ScriptServer& server = ScriptServer::getInstance();
    const ScriptClass* cls = server.getScriptClass(className_);
    if (cls && cls->onInit) {
        cls->onInit(*this);
    }
}

void ScriptInstance::update(float dt) {
    ScriptServer& server = ScriptServer::getInstance();
    const ScriptClass* cls = server.getScriptClass(className_);
    if (cls && cls->onUpdate) {
        cls->onUpdate(*this, dt);
    }
}

void ScriptInstance::destroy() {
    ScriptServer& server = ScriptServer::getInstance();
    const ScriptClass* cls = server.getScriptClass(className_);
    if (cls && cls->onDestroy) {
        cls->onDestroy(*this);
    }
}

// ============================================================================
// ScriptServer
// ============================================================================

ScriptServer& ScriptServer::getInstance() {
    static ScriptServer instance;
    return instance;
}

std::string ScriptServer::registerScriptClass(
    const std::string& name,
    const std::string& baseClass,
    std::function<Object*()> constructor) {
    // Also register in ClassDB
    ClassDB::getInstance().registerClass(name, baseClass, std::move(constructor));

    ScriptClass sc;
    sc.name = name;
    sc.baseClass = baseClass;

    if (classes_.find(name) != classes_.end()) {
        std::cerr << "ScriptServer: Script class '" << name << "' already registered, replacing\n";
    }
    classes_[name] = std::move(sc);
    return name;
}

void ScriptServer::registerAbstractScriptClass(
    const std::string& name,
    const std::string& baseClass) {
    ClassDB::getInstance().registerAbstract(name, baseClass);

    ScriptClass sc;
    sc.name = name;
    sc.baseClass = baseClass;

    if (classes_.find(name) != classes_.end()) {
        std::cerr << "ScriptServer: Script class '" << name << "' already registered, replacing\n";
    }
    classes_[name] = std::move(sc);
}

void ScriptServer::registerMethod(
    const std::string& className,
    const std::string& methodName,
    std::function<std::any(ScriptInstance&, std::vector<std::any>)> invoke) {
    auto it = classes_.find(className);
    if (it == classes_.end()) {
        std::cerr << "ScriptServer: Cannot register method '" << methodName
                  << "' on unregistered script '" << className << "'\n";
        return;
    }

    // Remove existing
    auto& methods = it->second.methods;
    methods.erase(
        std::remove_if(methods.begin(), methods.end(),
                       [&](const ScriptMethod& m) { return m.name == methodName; }),
        methods.end());

    methods.emplace_back(methodName, std::move(invoke));

    // Also register in ClassDB so the object can call it
    ClassDB::getInstance().registerMethod(className, methodName,
        [className, methodName](Object& obj, std::vector<std::any> args) -> std::any {
            ScriptServer& server = ScriptServer::getInstance();
            const ScriptClass* cls = server.getScriptClass(className);
            if (!cls) return std::any();
            const ScriptMethod* m = cls->findMethod(methodName);
            if (!m) return std::any();
            ScriptInstance inst(className, &obj);
            return m->invoke(inst, std::move(args));
        });
}

void ScriptServer::registerProperty(
    const std::string& className,
    const std::string& propName,
    std::type_index type,
    std::function<std::any(ScriptInstance&)> getter,
    std::function<void(ScriptInstance&, std::any)> setter) {
    auto it = classes_.find(className);
    if (it == classes_.end()) {
        std::cerr << "ScriptServer: Cannot register property '" << propName
                  << "' on unregistered script '" << className << "'\n";
        return;
    }

    auto& props = it->second.properties;
    props.erase(
        std::remove_if(props.begin(), props.end(),
                       [&](const ScriptProperty& p) { return p.name == propName; }),
        props.end());

    props.emplace_back(propName, type, std::move(getter), std::move(setter));

    // Also register in ClassDB
    ClassDB::getInstance().registerProperty(className, propName, type, std::any());
}

void ScriptServer::registerOnInit(
    const std::string& className,
    std::function<void(ScriptInstance&)> fn) {
    auto it = classes_.find(className);
    if (it != classes_.end()) {
        it->second.onInit = std::move(fn);
    }
}

void ScriptServer::registerOnUpdate(
    const std::string& className,
    std::function<void(ScriptInstance&, float)> fn) {
    auto it = classes_.find(className);
    if (it != classes_.end()) {
        it->second.onUpdate = std::move(fn);
    }
}

void ScriptServer::registerOnDestroy(
    const std::string& className,
    std::function<void(ScriptInstance&)> fn) {
    auto it = classes_.find(className);
    if (it != classes_.end()) {
        it->second.onDestroy = std::move(fn);
    }
}

ScriptInstance* ScriptServer::createInstance(Object* object) {
    if (!object) return nullptr;
    const std::string className = object->getClass();

    // Check if this is a script class
    auto it = classes_.find(className);
    if (it == classes_.end()) {
        std::cerr << "ScriptServer: Cannot create instance for non-script class '" << className << "'\n";
        return nullptr;
    }

    ScriptInstance* inst = new ScriptInstance(className, object);
    instances_[inst] = className;
    return inst;
}

ScriptInstance* ScriptServer::createInstanceByName(const std::string& className) {
    // Instantiate the object via ClassDB
    Object* object = ClassDB::getInstance().instantiate(className);
    if (!object) {
        std::cerr << "ScriptServer: Cannot instantiate script class '" << className << "'\n";
        return nullptr;
    }

    // Create the script instance
    ScriptInstance* inst = createInstance(object);
    if (inst) {
        inst->init();  // Call onInit
    }
    return inst;
}

void ScriptServer::destroyInstance(ScriptInstance* instance) {
    if (!instance) return;

    instance->destroy();  // Call onDestroy

    auto it = instances_.find(instance);
    if (it != instances_.end()) {
        // Delete the underlying object
        delete instance->getObject();
        instances_.erase(it);
    }
    delete instance;
}

bool ScriptServer::hasScriptClass(const std::string& className) const {
    return classes_.find(className) != classes_.end();
}

const ScriptClass* ScriptServer::getScriptClass(const std::string& className) const {
    auto it = classes_.find(className);
    return it != classes_.end() ? &it->second : nullptr;
}

std::vector<std::string> ScriptServer::getScriptClassNames() const {
    std::vector<std::string> names;
    names.reserve(classes_.size());
    for (const auto& [name, cls] : classes_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

void ScriptServer::updateAll(float dt) {
    // Need to iterate over a copy since update() could modify instances_
    auto copy = instances_;
    for (auto& [inst, className] : copy) {
        inst->update(dt);
    }
}

void ScriptServer::initAll() {
    auto copy = instances_;
    for (auto& [inst, className] : copy) {
        inst->init();
    }
}

void ScriptServer::destroyAll() {
    auto copy = instances_;
    for (auto& [inst, className] : copy) {
        destroyInstance(inst);
    }
}

void ScriptServer::unregisterScriptClass(const std::string& className) {
    classes_.erase(className);
}

void ScriptServer::clear() {
    destroyAll();
    classes_.clear();
}

bool ScriptServer::callObjectMethod(Object& object, const std::string& methodName,
                                    std::vector<std::any> args) {
    const std::string className = object.getClass();
    auto it = classes_.find(className);
    if (it == classes_.end()) return false;

    const ScriptMethod* method = it->second.findMethod(methodName);
    if (!method) return false;

    // Create a temporary ScriptInstance to dispatch
    ScriptInstance inst(className, &object);
    method->invoke(inst, std::move(args));
    return true;
}

std::any ScriptServer::getObjectProperty(Object& object, const std::string& propName) {
    const std::string className = object.getClass();
    auto it = classes_.find(className);
    if (it == classes_.end()) {
        return object.getProperty(propName);
    }

    const ScriptProperty* prop = it->second.findProperty(propName);
    if (!prop) {
        return object.getProperty(propName);
    }

    ScriptInstance inst(className, &object);
    return prop->getter(inst);
}

void ScriptServer::setObjectProperty(Object& object, const std::string& propName, std::any value) {
    const std::string className = object.getClass();
    auto it = classes_.find(className);
    if (it == classes_.end()) {
        object.setProperty(propName, std::move(value));
        return;
    }

    const ScriptProperty* prop = it->second.findProperty(propName);
    if (!prop) {
        object.setProperty(propName, std::move(value));
        return;
    }

    ScriptInstance inst(className, &object);
    prop->setter(inst, std::move(value));
}

} // namespace fm
