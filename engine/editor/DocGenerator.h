// FM Engine — class reference generator (Godot `--doctool` equivalent).
//
// Godot's documentation pipeline (main.cpp --doctool, DocTools::generate,
// DocTools::merge_from, DocTools::save_classes) rests on one rule: the
// *skeleton* (classes, methods, arguments, members, defaults, constants) is
// generated from the engine's reflection data, and humans only write the
// prose. Re-running the generator after an API change adds new items,
// drops removed ones, and keeps every existing description.
//
// FM has three reflection sources, each turned into DocData::ClassDoc:
//   * ClassDB (engine/scripting/ClassDB.h): classes, base classes,
//     properties (type + default), methods          -> api_type "core"
//   * FM Flow node types (flowNodeTypeNames + createFlowNode): one class per
//     node, input pins -> members "in_<pin>", data output pins -> members
//     "out_<pin>", exec outputs (and legacy untyped "none" control
//     outputs such as If true/false) -> signals      -> api_type "flow"
//   * FM Script natives (ScriptInterpreter::nativeNames): methods of the
//     "@FMScript" global scope (Godot @GDScript)     -> api_type "script"
//
// The functions are templates over the source types, so this header does
// not force a dependency on Flow.h / ClassDB.cpp — callers pass the objects.
#pragma once

#include <core/DocData.h>
#include <editor/DocMarkdown.h>

#include <any>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <typeindex>
#include <vector>

namespace fm {
namespace docgen {

// Identifier-safe pin/member name ("Delta Time" -> "delta_time").
inline std::string memberName(const std::string& pin) {
    std::string out;
    for (char ch : pin) {
        unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u)) out += static_cast<char>(std::tolower(u));
        else if (!out.empty() && out.back() != '_') out += '_';
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? "value" : out;
}

// std::type_index -> doc type name. Extend `extra` for engine types.
inline std::string typeName(std::type_index t, const std::map<std::type_index, std::string>& extra = {}) {
    if (auto it = extra.find(t); it != extra.end()) return it->second;
    if (t == typeid(float) || t == typeid(double)) return "float";
    if (t == typeid(int) || t == typeid(long) || t == typeid(long long) || t == typeid(unsigned) ||
        t == typeid(std::int64_t) || t == typeid(std::uint32_t))
        return "int";
    if (t == typeid(bool)) return "bool";
    if (t == typeid(std::string) || t == typeid(const char*)) return "String";
    return "Variant";
}

// std::any -> default value text (Godot get_default_value_string).
inline std::string anyToString(const std::any& v) {
    if (!v.has_value()) return "";
    auto num = [](double d) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%g", d);
        std::string s = buf;
        if (s.find_first_of(".eEn") == std::string::npos) s += ".0";  // keep "1.0" a float
        return s;
    };
    if (v.type() == typeid(float)) return num(std::any_cast<float>(v));
    if (v.type() == typeid(double)) return num(std::any_cast<double>(v));
    if (v.type() == typeid(int)) return std::to_string(std::any_cast<int>(v));
    if (v.type() == typeid(long long)) return std::to_string(std::any_cast<long long>(v));
    if (v.type() == typeid(bool)) return std::any_cast<bool>(v) ? "true" : "false";
    if (v.type() == typeid(std::string)) return "\"" + std::any_cast<std::string>(v) + "\"";
    if (v.type() == typeid(const char*)) return std::string("\"") + std::any_cast<const char*>(v) + "\"";
    return "";
}

// ---------------------------------------------------------------------------
// ClassDB -> docs (Godot DocTools::generate, class/property/method part).
// FM ClassMethod has no argument metadata, so methods are documented as
// vararg with a Variant return until the binding records signatures.
// ---------------------------------------------------------------------------
template <typename DB>
int addClassDB(DocTools& docs, const DB& db, const std::string& apiType = "core",
               const std::map<std::type_index, std::string>& types = {}) {
    int n = 0;
    for (const std::string& name : db.getClassNames()) {
        const auto* info = db.getClass(name);
        if (!info) continue;
        DocData::ClassDoc c;
        c.name = info->name;
        c.inherits = info->baseClass;
        c.apiType = apiType;
        const auto* base = info->baseClass.empty() ? nullptr : db.getClass(info->baseClass);
        for (const auto& p : info->properties) {
            // Godot only lists inherited properties again when the default
            // changes ("overrides"); otherwise they live on the base page.
            const auto* bp = base ? base->findProperty(p.name) : nullptr;
            DocData::PropertyDoc d;
            d.name = p.name;
            d.type = typeName(p.type, types);
            d.defaultValue = anyToString(p.defaultValue);
            if (bp) {
                if (anyToString(bp->defaultValue) == d.defaultValue) continue;
                d.overrides = info->baseClass;
                d.overridden = true;
            }
            c.properties.push_back(std::move(d));
        }
        for (const auto& m : info->methods) {
            if (base && base->findMethod(m.name)) continue;  // inherited
            DocData::MethodDoc d;
            d.name = m.name;
            d.returnType = "Variant";
            d.qualifiers = "vararg";
            c.methods.push_back(std::move(d));
        }
        if (!info->canInstantiate) c.keywords = "abstract";
        docs.addDoc(c);
        ++n;
    }
    return n;
}

// ---------------------------------------------------------------------------
// FM Flow nodes -> docs. `make(type)` returns a node (unique_ptr-like) with
// `label`, `inputs`, `outputs`; `pinType(pin)` names a pin type ("exec" for
// execution pins); `pinDefault(pin)` renders an input's default.
// ---------------------------------------------------------------------------
template <typename Make, typename PinTypeFn, typename PinDefaultFn>
int addFlowNodes(DocTools& docs, const std::vector<std::string>& types, Make make, PinTypeFn pinType,
                 PinDefaultFn pinDefault, const std::string& baseClass = "FlowNode") {
    if (!docs.hasDoc(baseClass)) {
        DocData::ClassDoc base;
        base.name = baseClass;
        base.apiType = "flow";
        base.keywords = "abstract";
        docs.addDoc(base);
    }
    int n = 0;
    for (const std::string& type : types) {
        auto node = make(type);
        if (!node) continue;
        DocData::ClassDoc c;
        c.name = type;
        c.inherits = baseClass;
        c.apiType = "flow";
        if (!node->label.empty() && node->label != type) c.keywords = node->label;
        std::set<std::string> used;
        auto unique = [&](std::string nm) {
            std::string base = nm;
            for (int i = 2; used.count(nm); ++i) nm = base + "_" + std::to_string(i);
            used.insert(nm);
            return nm;
        };
        for (const auto& pin : node->inputs) {
            const std::string t = pinType(pin);
            if (t == "exec" || t == "none") continue;  // control inputs are implicit
            DocData::PropertyDoc d;
            d.name = unique("in_" + memberName(pin.name));
            d.type = t;
            d.defaultValue = pinDefault(pin);
            d.setter = "input";
            c.properties.push_back(std::move(d));
        }
        for (const auto& pin : node->outputs) {
            const std::string t = pinType(pin);
            if (t == "exec" || t == "none") {
                DocData::MethodDoc s;
                s.name = memberName(pin.name);
                c.signals.push_back(std::move(s));
                continue;
            }
            DocData::PropertyDoc d;
            d.name = unique("out_" + memberName(pin.name));
            d.type = t;
            d.getter = "output";
            c.properties.push_back(std::move(d));
        }
        docs.addDoc(c);
        ++n;
    }
    return n;
}

// ---------------------------------------------------------------------------
// Script natives -> methods of a global-scope class (Godot @GDScript).
// ---------------------------------------------------------------------------
inline void addNatives(DocTools& docs, const std::vector<std::string>& names,
                       const std::string& className = "@FMScript", const std::string& apiType = "script") {
    DocData::ClassDoc c;
    c.name = className;
    c.apiType = apiType;
    for (const auto& n : names) {
        DocData::MethodDoc m;
        m.name = n;
        m.returnType = "Variant";
        m.qualifiers = "vararg";
        c.methods.push_back(std::move(m));
    }
    docs.addDoc(c);
}

// ---------------------------------------------------------------------------
// Godot main.cpp --doctool: load the existing XML from `dir`, merge the
// hand-written prose into the freshly generated `generated`, erase the old
// files (removed classes disappear) and save. Returns the number of classes
// written, or -1 (with `error`) when the existing XML is malformed — in that
// case nothing on disk is touched.
// ---------------------------------------------------------------------------
inline int regenerate(DocTools& generated, const std::string& dir, std::string* error = nullptr,
                      const std::string& schemaFile = "") {
    DocTools existing;
    std::error_code ec;
    if (std::filesystem::is_directory(dir, ec)) {
        if (existing.loadClasses(dir, error) < 0) return -1;
    }
    generated.mergeFrom(existing);
    generated.eraseClasses(dir);
    if (!generated.saveClasses(dir, schemaFile)) {
        if (error) *error = "cannot write to " + dir;
        return -1;
    }
    return static_cast<int>(generated.classes.size());
}

// Renders every class + index.md into `dir`. Returns the cross-reference
// errors (make_rst exits non-zero when this is non-empty).
inline std::vector<std::string> renderMarkdown(const DocTools& docs, const std::string& dir,
                                               const std::set<std::string>& extraTypes = {}) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    DocMarkdown md(docs);
    md.builtinTypes.insert(extraTypes.begin(), extraTypes.end());
    for (const auto& [name, c] : docs.classes) {
        std::ofstream f(std::filesystem::path(dir) / (name + ".md"), std::ios::binary);
        f << md.classPage(c);
    }
    std::ofstream idx(std::filesystem::path(dir) / "index.md", std::ios::binary);
    idx << md.indexPage();
    return md.errors();
}

} // namespace docgen
} // namespace fm
