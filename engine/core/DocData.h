// FM Engine — class reference documentation model.
//
// Port of Godot's documentation pipeline:
//   core/doc_data.h           DocData::{Argument,Method,Constant,Property,
//                             ThemeItem,Tutorial,Enum,Class}Doc + ordering
//   editor/doc/doc_tools.cpp  DocTools: add/remove/has, merge_from (keep the
//                             hand-written text when the skeleton is
//                             regenerated), XML load/save (_load,
//                             _write_method_doc, save_classes, erase_classes)
//   doc/class.xsd             the XML format (written verbatim, so files are
//                             schema-compatible with Godot's class.xsd)
//   doc/tools/doc_status.py   ClassStatus / ClassStatusProgress completeness
//
// Godot's ideology, which FM follows:
//   1. The API skeleton is GENERATED from runtime reflection (ClassDB, Flow
//      node registry, FM Script builtins) — never written by hand, so it
//      can't drift from the code.
//   2. Humans write only the prose (brief/description per class and item);
//      regenerating merges the old prose into the new skeleton.
//   3. One XML file per class, stable ordering, so diffs stay reviewable.
//   4. Completeness is measured (doc_status) and cross-references are
//      validated when rendering (make_rst) — see editor/DocMarkdown.h.
#pragma once

#include <core/XMLParser.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fm {

namespace doc_detail {
namespace natural_detail {
inline bool isDigit(char c) { return c >= '0' && c <= '9'; }
// Godot ustring.cpp natural_cmp_common: compares the digit runs at a/b by
// value (length after leading zeros, then lexicographically) and advances
// both cursors past them.
inline int cmpDigits(const char*& a, const char*& b) {
    const char* as = a;
    const char* bs = b;
    while (isDigit(*a)) ++a;
    while (isDigit(*b)) ++b;
    while (*as == '0') ++as;
    while (*bs == '0') ++bs;
    const auto al = a - as, bl = b - bs;
    if (al != bl) return al < bl ? -1 : 1;
    for (; as != a && bs != b; ++as, ++bs)
        if (*as != *bs) return static_cast<unsigned char>(*as) < static_cast<unsigned char>(*bs) ? -1 : 1;
    return 0;
}
inline int upper(char c) { return (c >= 'a' && c <= 'z') ? c - 32 : static_cast<unsigned char>(c); }
// Godot naturalcasecmp_to_base / naturalnocasecmp_to_base.
inline int cmp(const char* a, const char* b, bool nocase) {
    while (*a == '.' || *b == '.') {  // leading dots sort first
        if (*a++ != '.') return 1;
        if (*b++ != '.') return -1;
        if (!*b) return 1;
        if (!*a) return -1;
    }
    while (*a) {
        if (!*b) return 1;
        if (isDigit(*a)) {
            if (!isDigit(*b)) return -1;  // digits sort before other characters
            if (int r = cmpDigits(a, b)) return r;
        } else if (isDigit(*b)) {
            return 1;
        } else {
            const int ca = nocase ? upper(*a) : static_cast<unsigned char>(*a);
            const int cb = nocase ? upper(*b) : static_cast<unsigned char>(*b);
            if (ca != cb) return ca < cb ? -1 : 1;
            ++a;
            ++b;
        }
    }
    return *b ? -1 : 0;
}
} // namespace natural_detail

// Godot String::naturalcasecmp_to — natural ("item2" < "item10") and
// case-SENSITIVE ("IP" < "Input"). This is the order of doc members,
// methods and theme items.
inline int naturalCaseCmp(const std::string& a, const std::string& b) {
    return natural_detail::cmp(a.c_str(), b.c_str(), false);
}
// Godot String::naturalnocasecmp_to — natural, case-insensitive (editor
// lists, file dialogs).
inline int naturalNoCaseCmp(const std::string& a, const std::string& b) {
    return natural_detail::cmp(a.c_str(), b.c_str(), true);
}

inline std::string strip(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

// Removes the common leading indentation and surrounding blank lines
// (Godot's make_rst/EditorHelp dedent of XML text blocks).
inline std::string dedent(const std::string& text) {
    std::vector<std::string> lines;
    std::stringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    while (!lines.empty() && strip(lines.front()).empty()) lines.erase(lines.begin());
    while (!lines.empty() && strip(lines.back()).empty()) lines.pop_back();
    std::size_t indent = std::string::npos;
    for (const auto& l : lines) {
        if (strip(l).empty()) continue;
        std::size_t k = 0;
        while (k < l.size() && (l[k] == '\t' || l[k] == ' ')) ++k;
        indent = std::min(indent, k);
    }
    if (indent == std::string::npos) indent = 0;
    std::string out;
    for (std::size_t n = 0; n < lines.size(); ++n) {
        if (n) out += '\n';
        out += lines[n].size() >= indent ? lines[n].substr(indent) : strip(lines[n]);
    }
    return out;
}
} // namespace doc_detail

// ============================================================================
// DocData — the documentation model (core/doc_data.h)
// ============================================================================
struct DocData {
    struct ArgumentDoc {
        std::string name;
        std::string type;
        std::string enumeration;
        bool isBitfield = false;
        std::string defaultValue;
        bool operator<(const ArgumentDoc& o) const {
            return name == o.name ? type < o.type : name < o.name;
        }
    };

    // Methods, constructors, operators, signals and annotations.
    struct MethodDoc {
        std::string name;
        std::string returnType;
        std::string returnEnum;
        bool returnIsBitfield = false;
        std::string qualifiers;  // "const", "static", "virtual", "vararg"...
        std::string description;
        bool isDeprecated = false;
        std::string deprecatedMessage;
        bool isExperimental = false;
        std::string experimentalMessage;
        std::vector<ArgumentDoc> arguments;
        std::vector<int> errorsReturned;
        std::string keywords;
        // Godot ordering: natural (case-sensitive) by name; same-name entries
        // are constructors/operators ordered by arguments.
        bool operator<(const MethodDoc& o) const {
            if (name == o.name) {
                if (name.rfind("operator", 0) == 0) {
                    if (arguments.size() == o.arguments.size()) {
                        if (arguments.empty()) return false;
                        return arguments[0].type < o.arguments[0].type;
                    }
                    return arguments.size() < o.arguments.size();
                }
                // Constructors: default, copy, then by first argument.
                if (arguments.empty() || o.arguments.empty()) return arguments.size() < o.arguments.size();
                // Copy-like constructors (first argument of the class's own
                // type) come next. Godot returns true both ways when *both*
                // are copy-like (Array(from) vs Array(base, type, ...)),
                // which is not a strict weak ordering; FM treats them as
                // equivalent so stable_sort keeps their source order — the
                // same output Godot produces, without the undefined
                // behaviour.
                const bool copyA = arguments[0].type == returnType;
                const bool copyB = o.arguments[0].type == o.returnType;
                if (copyA || copyB) return copyA && !copyB;
                return arguments[0] < o.arguments[0];
            }
            return doc_detail::naturalCaseCmp(name, o.name) < 0;
        }
    };

    struct ConstantDoc {
        std::string name;
        std::string value;
        bool isValueValid = true;
        std::string enumeration;
        bool isBitfield = false;
        std::string description;
        bool isDeprecated = false;
        std::string deprecatedMessage;
        bool isExperimental = false;
        std::string experimentalMessage;
        std::string keywords;
        bool operator<(const ConstantDoc& o) const { return name < o.name; }
    };

    struct PropertyDoc {
        std::string name;
        std::string type;
        std::string enumeration;
        bool isBitfield = false;
        std::string description;
        std::string setter, getter;
        std::string defaultValue;
        bool overridden = false;
        std::string overrides;
        bool isDeprecated = false;
        std::string deprecatedMessage;
        bool isExperimental = false;
        std::string experimentalMessage;
        std::string keywords;
        bool operator<(const PropertyDoc& o) const { return doc_detail::naturalCaseCmp(name, o.name) < 0; }
    };

    struct ThemeItemDoc {
        std::string name;
        std::string type;
        std::string dataType;  // "color", "constant", "font", "icon", "style"...
        std::string description;
        bool isDeprecated = false;
        std::string deprecatedMessage;
        bool isExperimental = false;
        std::string experimentalMessage;
        std::string defaultValue;
        std::string keywords;
        bool operator<(const ThemeItemDoc& o) const {
            return dataType == o.dataType ? doc_detail::naturalCaseCmp(name, o.name) < 0 : dataType < o.dataType;
        }
    };

    struct TutorialDoc {
        std::string link;
        std::string title;
    };

    struct EnumDoc {
        std::string description;
        bool isBitfield = false;
        bool isDeprecated = false;
        std::string deprecatedMessage;
        bool isExperimental = false;
        std::string experimentalMessage;
    };

    struct ClassDoc {
        std::string name;
        std::string inherits;
        std::string apiType;  // "core", "editor", "flow", "script"...
        std::string briefDescription;
        std::string description;
        std::string keywords;
        std::vector<TutorialDoc> tutorials;
        std::vector<MethodDoc> constructors;
        std::vector<MethodDoc> methods;
        std::vector<MethodDoc> operators;
        std::vector<MethodDoc> signals;
        std::vector<ConstantDoc> constants;
        std::map<std::string, EnumDoc> enums;
        std::vector<PropertyDoc> properties;
        std::vector<MethodDoc> annotations;
        std::vector<ThemeItemDoc> themeProperties;
        bool isDeprecated = false;
        std::string deprecatedMessage;
        bool isExperimental = false;
        std::string experimentalMessage;
        bool operator<(const ClassDoc& o) const { return name < o.name; }

        // Sorts every list (Godot sorts before saving so files are stable).
        void sortAll() {
            std::stable_sort(constructors.begin(), constructors.end());
            std::stable_sort(methods.begin(), methods.end());
            std::stable_sort(operators.begin(), operators.end());
            std::stable_sort(signals.begin(), signals.end());
            std::stable_sort(properties.begin(), properties.end());
            std::stable_sort(annotations.begin(), annotations.end());
            std::stable_sort(themeProperties.begin(), themeProperties.end());
            // Constants keep declaration order (enum values are ordered).
        }
        const MethodDoc* findMethod(const std::string& n) const {
            for (const auto& m : methods) if (m.name == n) return &m;
            return nullptr;
        }
        const PropertyDoc* findProperty(const std::string& n) const {
            for (const auto& p : properties) if (p.name == n) return &p;
            return nullptr;
        }
        const MethodDoc* findSignal(const std::string& n) const {
            for (const auto& s : signals) if (s.name == n) return &s;
            return nullptr;
        }
        const ConstantDoc* findConstant(const std::string& n) const {
            for (const auto& c : constants) if (c.name == n) return &c;
            return nullptr;
        }
    };
};

// ============================================================================
// DocTools — editor/doc/doc_tools.cpp
// ============================================================================
class DocTools {
public:
    std::map<std::string, DocData::ClassDoc> classes;
    // Base class name -> names of classes that inherit it.
    std::map<std::string, std::set<std::string>> inheriting;

    void addDoc(const DocData::ClassDoc& c) {
        if (c.name.empty()) return;
        if (auto it = classes.find(c.name); it != classes.end()) unlinkInherit(it->second);
        classes[c.name] = c;
        inheriting[c.inherits].insert(c.name);
    }
    bool removeDoc(const std::string& name) {
        auto it = classes.find(name);
        if (it == classes.end()) return false;
        unlinkInherit(it->second);
        classes.erase(it);
        return true;
    }
    bool hasDoc(const std::string& name) const { return classes.count(name) != 0; }
    const DocData::ClassDoc* getDoc(const std::string& name) const {
        auto it = classes.find(name);
        return it == classes.end() ? nullptr : &it->second;
    }
    void clear() { classes.clear(); inheriting.clear(); }

    // Copies hand-written text from `from` (usually the XML on disk) into
    // this freshly generated skeleton. Items that no longer exist in the
    // code are dropped; new items keep empty descriptions.
    void mergeFrom(const DocTools& from) {
        for (auto& [name, c] : classes) {
            auto it = from.classes.find(name);
            if (it == from.classes.end()) continue;
            const auto& cf = it->second;
            c.isDeprecated = cf.isDeprecated;
            c.deprecatedMessage = cf.deprecatedMessage;
            c.isExperimental = cf.isExperimental;
            c.experimentalMessage = cf.experimentalMessage;
            c.keywords = cf.keywords;
            c.description = cf.description;
            c.briefDescription = cf.briefDescription;
            c.tutorials = cf.tutorials;
            mergeConstructors(c.constructors, cf.constructors);
            mergeMethods(c.methods, cf.methods);
            mergeMethods(c.signals, cf.signals);
            mergeMethods(c.annotations, cf.annotations);
            mergeMethods(c.operators, cf.operators);
            mergeNamed(c.constants, cf.constants);
            mergeNamed(c.properties, cf.properties);
            mergeNamed(c.themeProperties, cf.themeProperties);
            for (auto& [en, ed] : c.enums) {
                auto e = cf.enums.find(en);
                if (e != cf.enums.end()) {
                    ed.description = e->second.description;
                    ed.isDeprecated = e->second.isDeprecated;
                    ed.deprecatedMessage = e->second.deprecatedMessage;
                    ed.isExperimental = e->second.isExperimental;
                    ed.experimentalMessage = e->second.experimentalMessage;
                }
            }
        }
    }

    // ---- XML (doc/class.xsd format) ---------------------------------------
    // `schemaLocation` is written to xsi:noNamespaceSchemaLocation. Godot
    // uses a path relative to the output folder ("../class.xsd" for
    // doc/classes, "../../../doc/class.xsd" for modules/*/doc_classes).
    static std::string toXml(const DocData::ClassDoc& cdoc, const std::string& schemaLocation = "../class.xsd");
    // Parses one or more <class> documents from `xml` and adds them.
    // Returns the number of classes loaded; `error` set on malformed input.
    int loadXml(const std::string& xml, std::string* error = nullptr);

    // One <Class>.xml per class in `dir` (created if needed). When
    // `schemaFile` is given, the schema location is that file relative to
    // `dir` (Godot save_classes with use_relative_schema).
    bool saveClasses(const std::string& dir, const std::string& schemaFile = "") const;
    int loadClasses(const std::string& dir, std::string* error = nullptr);
    // Removes every .xml in `dir` (Godot erase_classes before regenerating).
    int eraseClasses(const std::string& dir) const;

private:
    void unlinkInherit(const DocData::ClassDoc& c) {
        auto it = inheriting.find(c.inherits);
        if (it == inheriting.end()) return;
        it->second.erase(c.name);
        if (it->second.empty()) inheriting.erase(it);
    }
    template <typename T>
    static void copyProse(T& to, const T& from) {
        to.description = from.description;
        to.isDeprecated = from.isDeprecated;
        to.deprecatedMessage = from.deprecatedMessage;
        to.isExperimental = from.isExperimental;
        to.experimentalMessage = from.experimentalMessage;
        to.keywords = from.keywords;
    }
    static void mergeMethods(std::vector<DocData::MethodDoc>& to, const std::vector<DocData::MethodDoc>& from) {
        for (auto& t : to)
            for (const auto& f : from)
                if (f.name == t.name) { copyProse(t, f); break; }
    }
    // Constructors repeat by name: match by the multiset of argument types
    // (Godot merge_constructors).
    static void mergeConstructors(std::vector<DocData::MethodDoc>& to, const std::vector<DocData::MethodDoc>& from) {
        for (auto& t : to) {
            for (const auto& f : from) {
                if (f.name != t.name || f.arguments.size() != t.arguments.size()) continue;
                std::vector<bool> used(t.arguments.size(), false);
                for (const auto& fa : f.arguments)
                    for (std::size_t j = 0; j < t.arguments.size(); ++j)
                        if (!used[j] && t.arguments[j].type == fa.type) { used[j] = true; break; }
                if (std::find(used.begin(), used.end(), false) != used.end()) continue;
                t.description = f.description;
                t.isDeprecated = f.isDeprecated;
                t.deprecatedMessage = f.deprecatedMessage;
                t.isExperimental = f.isExperimental;
                t.experimentalMessage = f.experimentalMessage;
                break;
            }
        }
    }
    template <typename T>
    static void mergeNamed(std::vector<T>& to, const std::vector<T>& from) {
        for (auto& t : to)
            for (const auto& f : from)
                if (f.name == t.name) { copyProse(t, f); break; }
    }
};

// ---------------------------------------------------------------------------
// XML writer (Godot DocTools::save_classes / _write_string / _write_method_doc)
// ---------------------------------------------------------------------------
namespace doc_detail {
inline std::string attr(const char* key, const std::string& v) {
    return std::string(" ") + key + "=\"" + xmlEscape(v) + "\"";
}
// Writes an indented text block, one tab level deeper than its tag.
inline void writeText(std::string& out, int tabs, const std::string& text) {
    std::string t = dedent(text);
    if (t.empty()) return;
    std::stringstream ss(t);
    std::string line;
    while (std::getline(ss, line)) {
        if (!strip(line).empty()) out += std::string(static_cast<std::size_t>(tabs), '\t') + xmlEscape(line, false);
        out += '\n';
    }
}
inline std::string tabs(int n) { return std::string(static_cast<std::size_t>(n), '\t'); }
inline std::string itemFlags(bool dep, const std::string& depMsg, bool exp, const std::string& expMsg,
                             const std::string& keywords) {
    std::string a;
    if (dep) a += attr("deprecated", depMsg);
    if (exp) a += attr("experimental", expMsg);
    if (!keywords.empty()) a += attr("keywords", keywords);
    return a;
}
inline void writeArgs(std::string& out, int t, const std::vector<DocData::ArgumentDoc>& args) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const auto& a = args[i];
        out += tabs(t) + "<param" + attr("index", std::to_string(i)) + attr("name", a.name) + attr("type", a.type);
        if (!a.enumeration.empty()) {
            out += attr("enum", a.enumeration);
            if (a.isBitfield) out += attr("is_bitfield", "true");
        }
        if (!a.defaultValue.empty()) out += attr("default", a.defaultValue);
        out += " />\n";
    }
}
inline void writeMethods(std::string& out, const char* group, const char* tag,
                         const std::vector<DocData::MethodDoc>& list, bool hasReturn) {
    if (list.empty()) return;
    out += tabs(1) + "<" + group + ">\n";
    for (const auto& m : list) {
        out += tabs(2) + "<" + tag + attr("name", m.name);
        if (!m.qualifiers.empty()) out += attr("qualifiers", m.qualifiers);
        out += itemFlags(m.isDeprecated, m.deprecatedMessage, m.isExperimental, m.experimentalMessage, m.keywords);
        out += ">\n";
        if (hasReturn && !m.returnType.empty()) {
            out += tabs(3) + "<return" + attr("type", m.returnType);
            if (!m.returnEnum.empty()) {
                out += attr("enum", m.returnEnum);
                if (m.returnIsBitfield) out += attr("is_bitfield", "true");
            }
            out += " />\n";
        }
        for (int e : m.errorsReturned) out += tabs(3) + "<returns_error" + attr("number", std::to_string(e)) + "/>\n";  // Godot writes no space here
        writeArgs(out, 3, m.arguments);
        out += tabs(3) + "<description>\n";
        writeText(out, 4, m.description);
        out += tabs(3) + "</description>\n";
        out += tabs(2) + "</" + tag + ">\n";
    }
    out += tabs(1) + "</" + group + ">\n";
}
} // namespace doc_detail

inline std::string DocTools::toXml(const DocData::ClassDoc& src, const std::string& schemaLocation) {
    using namespace doc_detail;
    DocData::ClassDoc c = src;
    c.sortAll();
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\" ?>\n";
    out += "<class" + attr("name", c.name);
    if (!c.inherits.empty()) out += attr("inherits", c.inherits);
    if (!c.apiType.empty()) out += attr("api_type", c.apiType);
    out += itemFlags(c.isDeprecated, c.deprecatedMessage, c.isExperimental, c.experimentalMessage, c.keywords);
    out += " xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"";
    out += " xsi:noNamespaceSchemaLocation=\"" + xmlEscape(schemaLocation) + "\">\n";
    out += tabs(1) + "<brief_description>\n";
    writeText(out, 2, c.briefDescription);
    out += tabs(1) + "</brief_description>\n";
    out += tabs(1) + "<description>\n";
    writeText(out, 2, c.description);
    out += tabs(1) + "</description>\n";
    out += tabs(1) + "<tutorials>\n";
    for (const auto& t : c.tutorials) {
        out += tabs(2) + "<link";
        if (!t.title.empty()) out += attr("title", t.title);
        out += ">" + xmlEscape(t.link, false) + "</link>\n";
    }
    out += tabs(1) + "</tutorials>\n";
    writeMethods(out, "constructors", "constructor", c.constructors, true);
    writeMethods(out, "methods", "method", c.methods, true);
    if (!c.properties.empty()) {
        out += tabs(1) + "<members>\n";
        for (const auto& p : c.properties) {
            out += tabs(2) + "<member" + attr("name", p.name) + attr("type", p.type) + attr("setter", p.setter) +
                   attr("getter", p.getter);
            if (!p.overrides.empty()) out += attr("overrides", p.overrides);
            if (!p.enumeration.empty()) {
                out += attr("enum", p.enumeration);
                if (p.isBitfield) out += attr("is_bitfield", "true");
            }
            if (!p.defaultValue.empty()) out += attr("default", p.defaultValue);
            out += itemFlags(p.isDeprecated, p.deprecatedMessage, p.isExperimental, p.experimentalMessage, p.keywords);
            if (!p.overrides.empty()) { out += " />\n"; continue; }
            out += ">\n";
            writeText(out, 3, p.description);
            out += tabs(2) + "</member>\n";
        }
        out += tabs(1) + "</members>\n";
    }
    writeMethods(out, "signals", "signal", c.signals, false);
    if (!c.constants.empty()) {
        out += tabs(1) + "<constants>\n";
        for (const auto& k : c.constants) {
            out += tabs(2) + "<constant" + attr("name", k.name) + attr("value", k.isValueValid ? k.value : "platform-dependent");
            if (!k.enumeration.empty()) {
                out += attr("enum", k.enumeration);
                if (k.isBitfield) out += attr("is_bitfield", "true");
            }
            out += itemFlags(k.isDeprecated, k.deprecatedMessage, k.isExperimental, k.experimentalMessage, k.keywords);
            out += ">\n";
            writeText(out, 3, k.description);
            out += tabs(2) + "</constant>\n";
        }
        out += tabs(1) + "</constants>\n";
    }
    writeMethods(out, "annotations", "annotation", c.annotations, true);
    if (!c.themeProperties.empty()) {
        out += tabs(1) + "<theme_items>\n";
        for (const auto& t : c.themeProperties) {
            out += tabs(2) + "<theme_item" + attr("name", t.name) + attr("data_type", t.dataType) + attr("type", t.type);
            if (!t.defaultValue.empty()) out += attr("default", t.defaultValue);
            out += itemFlags(t.isDeprecated, t.deprecatedMessage, t.isExperimental, t.experimentalMessage, t.keywords);
            out += ">\n";
            writeText(out, 3, t.description);
            out += tabs(2) + "</theme_item>\n";
        }
        out += tabs(1) + "</theme_items>\n";
    }
    writeMethods(out, "operators", "operator", c.operators, true);
    out += "</class>\n";
    return out;
}

// ---------------------------------------------------------------------------
// XML reader (Godot DocTools::_load / _parse_methods)
// ---------------------------------------------------------------------------
inline int DocTools::loadXml(const std::string& xml, std::string* error) {
    using doc_detail::dedent;
    XMLParser p;
    p.openBuffer(std::vector<std::uint8_t>(xml.begin(), xml.end()));
    int loaded = 0;
    auto fail = [&](const std::string& msg) {
        if (error) *error = "line " + std::to_string(p.getCurrentLine()) + ": " + msg;
        return -1;
    };
    // Reads the text content of the current element up to its end tag.
    auto readText = [&](const std::string& tag) {
        std::string text;
        if (p.isEmpty()) return text;
        while (p.read() == XMLParser::OK) {
            if (p.getNodeType() == XMLParser::NODE_TEXT || p.getNodeType() == XMLParser::NODE_CDATA)
                text += p.getNodeData();
            else if (p.getNodeType() == XMLParser::NODE_ELEMENT_END && p.getNodeName() == tag)
                break;
        }
        return dedent(text);
    };
    auto readFlags = [&](auto& item) {
        if (p.hasAttribute("deprecated")) {
            item.isDeprecated = true;
            item.deprecatedMessage = p.getNamedAttributeValue("deprecated");
        }
        if (p.hasAttribute("experimental")) {
            item.isExperimental = true;
            item.experimentalMessage = p.getNamedAttributeValue("experimental");
        }
    };
    auto readArg = [&]() {
        DocData::ArgumentDoc a;
        a.name = p.getNamedAttributeValueSafe("name");
        a.type = p.getNamedAttributeValueSafe("type");
        a.enumeration = p.getNamedAttributeValueSafe("enum");
        a.isBitfield = p.getNamedAttributeValueSafe("is_bitfield") == "true";
        a.defaultValue = p.getNamedAttributeValueSafe("default");
        return a;
    };
    // <methods>/<signals>/... : list of <tag> elements.
    auto readMethods = [&](const std::string& group, const std::string& tag, std::vector<DocData::MethodDoc>& list) {
        while (p.read() == XMLParser::OK) {
            if (p.getNodeType() == XMLParser::NODE_ELEMENT_END && p.getNodeName() == group) return;
            if (p.getNodeType() != XMLParser::NODE_ELEMENT || p.getNodeName() != tag) continue;
            DocData::MethodDoc m;
            m.name = p.getNamedAttributeValueSafe("name");
            m.qualifiers = p.getNamedAttributeValueSafe("qualifiers");
            m.keywords = p.getNamedAttributeValueSafe("keywords");
            readFlags(m);
            if (!p.isEmpty()) {
                while (p.read() == XMLParser::OK) {
                    if (p.getNodeType() == XMLParser::NODE_ELEMENT_END && p.getNodeName() == tag) break;
                    if (p.getNodeType() != XMLParser::NODE_ELEMENT) continue;
                    const std::string n = p.getNodeName();
                    if (n == "return") {
                        m.returnType = p.getNamedAttributeValueSafe("type");
                        m.returnEnum = p.getNamedAttributeValueSafe("enum");
                        m.returnIsBitfield = p.getNamedAttributeValueSafe("is_bitfield") == "true";
                    } else if (n == "returns_error") {
                        m.errorsReturned.push_back(std::atoi(p.getNamedAttributeValueSafe("number").c_str()));
                    } else if (n == "param") {
                        m.arguments.push_back(readArg());
                    } else if (n == "description") {
                        m.description = readText("description");
                    }
                }
            }
            list.push_back(std::move(m));
        }
    };

    DocData::ClassDoc* cur = nullptr;
    DocData::ClassDoc c;
    while (p.read() == XMLParser::OK) {
        if (p.getNodeType() == XMLParser::NODE_ELEMENT_END && p.getNodeName() == "class" && cur) {
            addDoc(c);
            ++loaded;
            cur = nullptr;
            continue;
        }
        if (p.getNodeType() != XMLParser::NODE_ELEMENT) continue;
        const std::string n = p.getNodeName();
        if (n == "class") {
            c = DocData::ClassDoc();
            cur = &c;
            c.name = p.getNamedAttributeValueSafe("name");
            if (c.name.empty()) return fail("<class> without name");
            c.inherits = p.getNamedAttributeValueSafe("inherits");
            c.apiType = p.getNamedAttributeValueSafe("api_type");
            c.keywords = p.getNamedAttributeValueSafe("keywords");
            readFlags(c);
            continue;
        }
        if (!cur) continue;
        if (n == "brief_description") c.briefDescription = readText(n);
        else if (n == "description") c.description = readText(n);
        else if (n == "tutorials") {
            while (p.read() == XMLParser::OK) {
                if (p.getNodeType() == XMLParser::NODE_ELEMENT_END && p.getNodeName() == "tutorials") break;
                if (p.getNodeType() == XMLParser::NODE_ELEMENT && p.getNodeName() == "link") {
                    DocData::TutorialDoc t;
                    t.title = p.getNamedAttributeValueSafe("title");
                    t.link = doc_detail::strip(readText("link"));
                    c.tutorials.push_back(t);
                }
            }
        } else if (n == "constructors") readMethods(n, "constructor", c.constructors);
        else if (n == "methods") readMethods(n, "method", c.methods);
        else if (n == "operators") readMethods(n, "operator", c.operators);
        else if (n == "signals") readMethods(n, "signal", c.signals);
        else if (n == "annotations") readMethods(n, "annotation", c.annotations);
        else if (n == "members") {
            while (p.read() == XMLParser::OK) {
                if (p.getNodeType() == XMLParser::NODE_ELEMENT_END && p.getNodeName() == "members") break;
                if (p.getNodeType() != XMLParser::NODE_ELEMENT || p.getNodeName() != "member") continue;
                DocData::PropertyDoc d;
                d.name = p.getNamedAttributeValueSafe("name");
                d.type = p.getNamedAttributeValueSafe("type");
                d.setter = p.getNamedAttributeValueSafe("setter");
                d.getter = p.getNamedAttributeValueSafe("getter");
                d.overrides = p.getNamedAttributeValueSafe("overrides");
                d.overridden = !d.overrides.empty();
                d.enumeration = p.getNamedAttributeValueSafe("enum");
                d.isBitfield = p.getNamedAttributeValueSafe("is_bitfield") == "true";
                d.defaultValue = p.getNamedAttributeValueSafe("default");
                d.keywords = p.getNamedAttributeValueSafe("keywords");
                readFlags(d);
                d.description = readText("member");
                c.properties.push_back(std::move(d));
            }
        } else if (n == "constants") {
            while (p.read() == XMLParser::OK) {
                if (p.getNodeType() == XMLParser::NODE_ELEMENT_END && p.getNodeName() == "constants") break;
                if (p.getNodeType() != XMLParser::NODE_ELEMENT || p.getNodeName() != "constant") continue;
                DocData::ConstantDoc k;
                k.name = p.getNamedAttributeValueSafe("name");
                k.value = p.getNamedAttributeValueSafe("value");
                k.isValueValid = k.value != "platform-dependent";
                k.enumeration = p.getNamedAttributeValueSafe("enum");
                k.isBitfield = p.getNamedAttributeValueSafe("is_bitfield") == "true";
                k.keywords = p.getNamedAttributeValueSafe("keywords");
                readFlags(k);
                k.description = readText("constant");
                if (!k.enumeration.empty()) c.enums[k.enumeration].isBitfield = k.isBitfield;
                c.constants.push_back(std::move(k));
            }
        } else if (n == "theme_items") {
            while (p.read() == XMLParser::OK) {
                if (p.getNodeType() == XMLParser::NODE_ELEMENT_END && p.getNodeName() == "theme_items") break;
                if (p.getNodeType() != XMLParser::NODE_ELEMENT || p.getNodeName() != "theme_item") continue;
                DocData::ThemeItemDoc t;
                t.name = p.getNamedAttributeValueSafe("name");
                t.type = p.getNamedAttributeValueSafe("type");
                t.dataType = p.getNamedAttributeValueSafe("data_type");
                t.defaultValue = p.getNamedAttributeValueSafe("default");
                t.keywords = p.getNamedAttributeValueSafe("keywords");
                readFlags(t);
                t.description = readText("theme_item");
                c.themeProperties.push_back(std::move(t));
            }
        }
    }
    if (cur) return fail("unterminated <class name=\"" + c.name + "\">");
    if (loaded == 0 && error) *error = "no <class> element found";
    return loaded;
}

inline bool DocTools::saveClasses(const std::string& dir, const std::string& schemaFile) const {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::string schema = "../class.xsd";
    if (!schemaFile.empty()) {
        auto rel = std::filesystem::relative(std::filesystem::absolute(schemaFile, ec),
                                             std::filesystem::absolute(dir, ec), ec);
        if (!ec && !rel.empty()) schema = rel.generic_string();
    }
    for (const auto& [name, c] : classes) {
        std::ofstream f(std::filesystem::path(dir) / (name + ".xml"), std::ios::binary);
        if (!f) return false;
        f << toXml(c, schema);
    }
    return true;
}

inline int DocTools::loadClasses(const std::string& dir, std::string* error) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) {
        if (error) *error = "not a directory: " + dir;
        return -1;
    }
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec))
        if (e.path().extension() == ".xml") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    int total = 0;
    for (const auto& f : files) {
        std::ifstream in(f, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        std::string err;
        int n = loadXml(ss.str(), &err);
        if (n < 0) {
            if (error) *error = f.filename().string() + ": " + err;
            return -1;
        }
        total += n;
    }
    return total;
}

inline int DocTools::eraseClasses(const std::string& dir) const {
    std::error_code ec;
    int n = 0;
    if (!std::filesystem::is_directory(dir, ec)) return 0;
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec))
        if (e.path().extension() == ".xml") files.push_back(e.path());
    for (const auto& f : files) n += std::filesystem::remove(f, ec) ? 1 : 0;
    return n;
}

// ============================================================================
// DocStatus — doc/tools/doc_status.py
// ============================================================================
struct DocProgress {
    int described = 0;
    int total = 0;
    void increment(bool d) { described += d ? 1 : 0; ++total; }
    bool isOk() const { return described >= total; }
    DocProgress operator+(const DocProgress& o) const { return {described + o.described, total + o.total}; }
    int percent() const { return total == 0 ? 100 : (described * 100) / total; }
};

struct DocClassStatus {
    std::string name;
    bool hasBrief = false;
    bool hasDescription = false;
    // methods, constants, members, theme_items, signals, constructors,
    // operators, annotations — same categories as doc_status.py.
    std::map<std::string, DocProgress> progress;

    static constexpr int kDescriptionWeight = 10;  // overall_progress_description_weight

    DocProgress items() const {
        DocProgress t;
        for (const auto& [k, v] : progress) t = t + v;
        return t;
    }
    DocProgress overall() const {
        DocProgress d{(int(hasBrief) + int(hasDescription)) * kDescriptionWeight, 2 * kDescriptionWeight};
        return d + items();
    }
    bool isOk() const { return hasBrief && hasDescription && items().isOk(); }

    // Godot counts deprecated/experimental items as documented.
    static DocClassStatus forClass(const DocData::ClassDoc& c) {
        using doc_detail::strip;
        DocClassStatus s;
        s.name = c.name;
        s.hasBrief = !strip(c.briefDescription).empty();
        s.hasDescription = !strip(c.description).empty();
        auto count = [&](const char* key, const auto& list) {
            DocProgress& p = s.progress[key];
            for (const auto& item : list)
                p.increment(item.isDeprecated || item.isExperimental || !strip(item.description).empty());
        };
        count("methods", c.methods);
        count("constants", c.constants);
        count("members", c.properties);
        count("theme_items", c.themeProperties);
        count("signals", c.signals);
        count("constructors", c.constructors);
        count("operators", c.operators);
        count("annotations", c.annotations);
        return s;
    }
};

struct DocStatusReport {
    std::vector<DocClassStatus> classes;
    DocClassStatus total;

    static DocStatusReport build(const DocTools& tools) {
        DocStatusReport r;
        r.total.name = "Total";
        int briefs = 0, descs = 0;
        for (const auto& [n, c] : tools.classes) {
            r.classes.push_back(DocClassStatus::forClass(c));
            const auto& s = r.classes.back();
            briefs += s.hasBrief;
            descs += s.hasDescription;
            for (const auto& [k, v] : s.progress) r.total.progress[k] = r.total.progress[k] + v;
        }
        r.total.hasBrief = briefs == static_cast<int>(r.classes.size());
        r.total.hasDescription = descs == static_cast<int>(r.classes.size());
        return r;
    }

    // Plain-text table like `doc_status.py -a`.
    std::string table() const {
        auto frac = [](const DocProgress& p) {
            return p.total == 0 ? std::string("-") : std::to_string(p.described) + "/" + std::to_string(p.total);
        };
        char buf[256];
        std::string out;
        std::snprintf(buf, sizeof buf, "%-28s %-7s %-7s %-9s %-9s %-9s %-9s %7s\n", "Name", "Brief", "Desc.",
                      "Methods", "Members", "Signals", "Consts", "Overall");
        out += buf;
        auto row = [&](const DocClassStatus& s) {
            auto get = [&](const char* k) {
                auto it = s.progress.find(k);
                return it == s.progress.end() ? DocProgress{} : it->second;
            };
            std::snprintf(buf, sizeof buf, "%-28s %-7s %-7s %-9s %-9s %-9s %-9s %6d%%\n", s.name.c_str(),
                          s.hasBrief ? "OK" : "MISSING", s.hasDescription ? "OK" : "MISSING",
                          frac(get("methods")).c_str(), frac(get("members")).c_str(), frac(get("signals")).c_str(),
                          frac(get("constants")).c_str(), s.overall().percent());
            out += buf;
        };
        for (const auto& s : classes) row(s);
        row(total);
        return out;
    }
};

} // namespace fm
