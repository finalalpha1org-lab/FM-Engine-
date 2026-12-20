// ============================================================================
// FM Engine — ClassDB Implementation (Step 28b)
// ============================================================================

#include "ClassDB.h"

#include <iostream>

#include <algorithm>
#include <sstream>

namespace fm {

// ============================================================================
// Object
// ============================================================================

bool Object::isClass(const std::string& className) const {
    ClassDB& db = ClassDB::getInstance();
    if (!db.hasClass(className)) return false;
    if (class_name_ == className) return true;

    // Walk up the class hierarchy
    std::string current = class_name_;
    while (!current.empty()) {
        if (current == className) return true;
        current = db.getBaseClass(current);
    }
    return false;
}

bool Object::hasProperty(const std::string& name) const {
    ClassDB& db = ClassDB::getInstance();
    // Walk the class hierarchy to find the property
    std::string current = class_name_;
    while (!current.empty()) {
        const ClassInfo* info = db.getClass(current);
        if (!info) break;
        if (info->findProperty(name)) return true;
        current = info->baseClass;
    }
    return false;
}

std::any Object::getProperty(const std::string& name) const {
    ClassDB& db = ClassDB::getInstance();
    // Walk the class hierarchy to find the property
    std::string current = class_name_;
    const ClassProperty* prop = nullptr;
    while (!current.empty()) {
        const ClassInfo* info = db.getClass(current);
        if (!info) break;
        prop = info->findProperty(name);
        if (prop) break;
        current = info->baseClass;
    }
    if (!prop) {
        std::cerr << "ClassDB: Property '" << name << "' not found on class '" << class_name_ << "'" << "\n";
        throw std::runtime_error("Property not found: " + name + " on " + class_name_);
    }

    // Check if the value was overridden
    auto it = propertyOverrides_.find(name);
    if (it != propertyOverrides_.end()) {
        return it->second;
    }

    return prop->defaultValue;
}

void Object::setProperty(const std::string& name, std::any value) {
    ClassDB& db = ClassDB::getInstance();
    // Walk the class hierarchy to find the property
    std::string current = class_name_;
    const ClassProperty* prop = nullptr;
    while (!current.empty()) {
        const ClassInfo* info = db.getClass(current);
        if (!info) break;
        prop = info->findProperty(name);
        if (prop) break;
        current = info->baseClass;
    }
    if (!prop) {
        std::cerr << "ClassDB: Property '" << name << "' not found on class '" << class_name_ << "'" << "\n";
        throw std::runtime_error("Property not found: " + name + " on " + class_name_);
    }

    if (prop->type != value.type()) {
        std::cerr << "ClassDB: Type mismatch for property '" << name
                  << "': expected " << prop->type.name()
                  << ", got " << value.type().name() << "\n";
        throw std::runtime_error("Property type mismatch: " + name);
    }

    // Store in the property override map
    propertyOverrides_[name] = std::move(value);
}

std::type_index Object::getPropertyType(const std::string& name) const {
    ClassDB& db = ClassDB::getInstance();
    // Walk the class hierarchy to find the property
    std::string current = class_name_;
    const ClassProperty* prop = nullptr;
    while (!current.empty()) {
        const ClassInfo* info = db.getClass(current);
        if (!info) break;
        prop = info->findProperty(name);
        if (prop) break;
        current = info->baseClass;
    }
    if (!prop) {
        std::cerr << "ClassDB: Property '" << name << "' not found on class '" << class_name_ << "'" << "\n";
        throw std::runtime_error("Property not found: " + name + " on " + class_name_);
    }
    return prop->type;
}

bool Object::hasMethod(const std::string& name) const {
    ClassDB& db = ClassDB::getInstance();
    // Walk the class hierarchy to find the method
    std::string current = class_name_;
    while (!current.empty()) {
        const ClassInfo* info = db.getClass(current);
        if (!info) break;
        if (info->findMethod(name)) return true;
        current = info->baseClass;
    }
    return false;
}

std::any Object::call(const std::string& name, std::vector<std::any> args) {
    ClassDB& db = ClassDB::getInstance();
    // Walk the class hierarchy to find the method
    std::string current = class_name_;
    const ClassMethod* method = nullptr;
    while (!current.empty()) {
        const ClassInfo* info = db.getClass(current);
        if (!info) break;
        method = info->findMethod(name);
        if (method) break;
        current = info->baseClass;
    }
    if (!method) {
        std::cerr << "ClassDB: Method '" << name << "' not found on class '" << class_name_ << "'" << "\n";
        throw std::runtime_error("Method not found: " + name + " on " + class_name_);
    }
    return method->invoke(*this, std::move(args));
}

std::vector<std::string> Object::getPropertyNames() const {
    std::vector<std::string> result;
    ClassDB& db = ClassDB::getInstance();
    const ClassInfo* info = db.getClass(class_name_);
    if (!info) return result;

    // Walk the hierarchy to collect all properties
    std::string current = class_name_;
    while (!current.empty()) {
        const ClassInfo* ci = db.getClass(current);
        if (!ci) break;
        for (const auto& p : ci->properties) {
            // Avoid duplicates
            if (std::find(result.begin(), result.end(), p.name) == result.end()) {
                result.push_back(p.name);
            }
        }
        current = ci->baseClass;
    }
    return result;
}

std::vector<std::string> Object::getMethodNames() const {
    std::vector<std::string> result;
    ClassDB& db = ClassDB::getInstance();
    const ClassInfo* info = db.getClass(class_name_);
    if (!info) return result;

    // Walk the hierarchy to collect all methods
    std::string current = class_name_;
    while (!current.empty()) {
        const ClassInfo* ci = db.getClass(current);
        if (!ci) break;
        for (const auto& m : ci->methods) {
            if (std::find(result.begin(), result.end(), m.name) == result.end()) {
                result.push_back(m.name);
            }
        }
        current = ci->baseClass;
    }
    return result;
}

// ============================================================================
// ClassDB
// ============================================================================

ClassDB& ClassDB::getInstance() {
    static ClassDB instance;
    return instance;
}

void ClassDB::registerClass(const std::string& name,
                            const std::string& baseClass,
                            std::function<Object*()> ctor,
                            bool canInstantiate) {
    ClassInfo info;
    info.name = name;
    info.baseClass = baseClass;
    info.canInstantiate = canInstantiate;
    info.constructor = std::move(ctor);

    if (classes_.find(name) != classes_.end()) {
        std::cerr << "ClassDB: Class '" << name << "' already registered, replacing" << "\n";
    }
    classes_[name] = std::move(info);
}

void ClassDB::registerAbstract(const std::string& name,
                               const std::string& baseClass) {
    ClassInfo info;
    info.name = name;
    info.baseClass = baseClass;
    info.canInstantiate = false;

    if (classes_.find(name) != classes_.end()) {
        std::cerr << "ClassDB: Class '" << name << "' already registered, replacing" << "\n";
    }
    classes_[name] = std::move(info);
}

void ClassDB::registerProperty(const std::string& className,
                               const std::string& propName,
                               std::type_index type,
                               std::any defaultValue) {
    auto it = classes_.find(className);
    if (it == classes_.end()) {
        std::cerr << "ClassDB: Cannot register property '" << propName
                  << "' on unregistered class '" << className << "'\n";
        return;
    }

    // Remove existing property with same name (re-registration)
    auto& props = it->second.properties;
    props.erase(
        std::remove_if(props.begin(), props.end(),
                       [&](const ClassProperty& p) { return p.name == propName; }),
        props.end());

    props.emplace_back(propName, type, std::move(defaultValue));
}

void ClassDB::registerMethod(const std::string& className,
                              const std::string& methodName,
                              std::function<std::any(Object&, std::vector<std::any>)> invoke) {
    auto it = classes_.find(className);
    if (it == classes_.end()) {
        std::cerr << "ClassDB: Cannot register method '" << methodName
                  << "' on unregistered class '" << className << "'\n";
        return;
    }

    auto& methods = it->second.methods;
    methods.erase(
        std::remove_if(methods.begin(), methods.end(),
                       [&](const ClassMethod& m) { return m.name == methodName; }),
        methods.end());

    methods.push_back({methodName, std::move(invoke)});
}

Object* ClassDB::instantiate(const std::string& className) const {
    auto it = classes_.find(className);
    if (it == classes_.end()) {
        std::cerr << "ClassDB: Cannot instantiate unknown class '" << className << "'" << "\n";
        return nullptr;
    }
    if (!it->second.canInstantiate || !it->second.constructor) {
        std::cerr << "ClassDB: Class '" << className << "' is not instantiable" << "\n";
        return nullptr;
    }
    return it->second.constructor();
}

bool ClassDB::hasClass(const std::string& className) const {
    return classes_.find(className) != classes_.end();
}

const ClassInfo* ClassDB::getClass(const std::string& className) const {
    auto it = classes_.find(className);
    return it != classes_.end() ? &it->second : nullptr;
}

bool ClassDB::isClassDerived(const std::string& className,
                             const std::string& baseName) const {
    if (className == baseName) return true;
    if (classes_.find(className) == classes_.end()) return false;

    std::string current = className;
    while (!current.empty()) {
        if (current == baseName) return true;
        auto it = classes_.find(current);
        if (it == classes_.end()) break;
        current = it->second.baseClass;
    }
    return false;
}

std::string ClassDB::getBaseClass(const std::string& className) const {
    auto it = classes_.find(className);
    if (it == classes_.end()) return "";
    return it->second.baseClass;
}

std::vector<std::string> ClassDB::getClassNames() const {
    std::vector<std::string> names;
    names.reserve(classes_.size());
    for (const auto& [name, info] : classes_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

void ClassDB::clear() {
    classes_.clear();
}

} // namespace fm
