// FM Engine — class reference renderer (BBCode -> Markdown) with
// cross-reference validation.
//
// Port of Godot doc/tools/make_rst.py (which renders the same XML to
// reStructuredText for docs.godotengine.org). FM renders Markdown instead,
// but keeps make_rst's rules:
//   * the tag sets: RESERVED_FORMATTING_TAGS (b i u lb rb code kbd center url
//     br), RESERVED_CODEBLOCK_TAGS (codeblock + per-language blocks inside
//     [codeblocks]), RESERVED_CROSSLINK_TAGS (method constructor operator
//     member signal constant enum annotation theme_item param),
//     RESERVED_ADMONITION_TAGS (important note tip warning), and bare
//     [ClassName] type links;
//   * every cross-reference is resolved against the loaded classes, and an
//     error is reported for each unresolved one ("Unresolved method
//     reference ..."), for empty links and for unclosed tags — the docs CI
//     fails on these, so broken links never ship;
//   * page layout: inheritance chain, "Inherited by", brief, description,
//     tutorials, summary tables, then detailed sections; deprecated /
//     experimental notices (make_deprecated_experimental).
#pragma once

#include <core/DocData.h>

#include <set>
#include <string>
#include <vector>

namespace fm {

class DocMarkdown {
public:
    explicit DocMarkdown(const DocTools& tools) : tools_(tools) {}

    // Types that are not classes but must not be reported as unresolved
    // (make_rst treats Variant types the same way).
    std::set<std::string> builtinTypes = {"void", "bool", "int", "float", "string", "String", "Vec2", "Vec3",
                                          "Vec4", "Quat", "Color", "Array", "Dictionary", "Variant", "exec",
                                          "any", "vec2", "vec3", "vec4", "Object"};

    const std::vector<std::string>& errors() const { return errors_; }
    void clearErrors() {
        errors_.clear();
        seen_.clear();
    }

    // Renders one class page.
    std::string classPage(const DocData::ClassDoc& c);
    // Index grouped by api_type (make_rst_index).
    std::string indexPage() const;
    // Renders a description block in the context of `cls` (and, for
    // [param], of method `method`).
    std::string formatText(const std::string& text, const DocData::ClassDoc& cls,
                           const DocData::MethodDoc* method = nullptr, const std::string& context = "");

    // Anchor id used for items ("method-foo", "member-bar"...).
    static std::string anchor(const std::string& kind, const std::string& name) {
        std::string a = kind + "-";
        for (char ch : name) a += (std::isalnum(static_cast<unsigned char>(ch)) || ch == '_') ? ch : '-';
        return a;
    }

private:
    const DocTools& tools_;
    std::vector<std::string> errors_;
    std::set<std::string> seen_;  // signatures render in the table and the details: report once

    void error(const DocData::ClassDoc& cls, const std::string& msg, const std::string& context) {
        std::string e = cls.name + ".xml: " + msg + (context.empty() ? "" : " in " + context) + ".";
        if (seen_.insert(e).second) errors_.push_back(std::move(e));
    }
    std::string typeLink(const std::string& type, const DocData::ClassDoc& cls, const std::string& context);
    // make_rst make_enum: "Class.Enum", "Variant.Enum" (lives in
    // @GlobalScope) or a bare name (current class, then @GlobalScope).
    std::string enumLink(const std::string& en, bool bitfield, const DocData::ClassDoc& cls,
                         const std::string& context, bool* resolved = nullptr, bool report = true);
    // Type column for a value that may be enum-typed.
    std::string valueType(const std::string& type, const std::string& en, bool bitfield,
                          const DocData::ClassDoc& cls, const std::string& context) {
        return en.empty() ? typeLink(type, cls, context) : enumLink(en, bitfield, cls, context);
    }
    std::string classLink(const std::string& name) const { return "[" + name + "](" + name + ".md)"; }
    std::string signature(const DocData::MethodDoc& m, const DocData::ClassDoc& cls, bool link,
                          const std::string& kind);
    std::string deprecatedExperimental(bool dep, const std::string& depMsg, bool exp, const std::string& expMsg,
                                       const DocData::ClassDoc& cls, const std::string& context);
    bool resolveCrossLink(const std::string& tag, const std::string& target, const DocData::ClassDoc& cls,
                          const DocData::MethodDoc* method, const std::string& context, std::string& out);
};

inline std::string DocMarkdown::typeLink(const std::string& type, const DocData::ClassDoc& cls,
                                         const std::string& context) {
    if (type.empty()) return "void";
    if (type.find('*') != std::string::npos) return "`" + type + "`";  // native pointer: not linked
    auto resolve = [&](const std::string& t) {
        if (tools_.hasDoc(t)) return classLink(t);
        if (!builtinTypes.count(t)) error(cls, "Unresolved type \"" + t + "\"", context);
        return "`" + t + "`";
    };
    // Typed array "Foo[]" -> Array[Foo].
    if (type.size() > 2 && type.compare(type.size() - 2, 2, "[]") == 0)
        return resolve("Array") + "[" + resolve(type.substr(0, type.size() - 2)) + "]";
    // Typed dictionary "Dictionary[K, V]".
    if (type.rfind("Dictionary[", 0) == 0 && type.back() == ']') {
        const std::string inner = type.substr(11, type.size() - 12);
        const std::size_t comma = inner.find(", ");
        const std::string k = inner.substr(0, comma);
        const std::string v = comma == std::string::npos ? "" : inner.substr(comma + 2);
        return resolve("Dictionary") + "[" + resolve(k) + ", " + resolve(v) + "]";
    }
    return resolve(type);
}

inline std::string DocMarkdown::enumLink(const std::string& t, bool bitfield, const DocData::ClassDoc& cls,
                                         const std::string& context, bool* resolved, bool report) {
    if (resolved) *resolved = true;
    std::string c, e;
    const std::size_t p = t.rfind('.');
    if (p != std::string::npos) {
        c = t.substr(0, p);
        e = t.substr(p + 1);
        if (c == "Variant") {  // Variant enums live in @GlobalScope but keep the prefix
            c = "@GlobalScope";
            e = "Variant." + e;
        }
    } else {
        c = cls.name;
        e = t;
        const auto* cur = tools_.getDoc(c);
        if (cur && !cur->enums.count(e)) c = "@GlobalScope";
    }
    const auto* tc = tools_.getDoc(c);
    if (tc && tc->enums.count(e)) {
        if (bitfield && !tc->enums.at(e).isBitfield) error(cls, "Enum \"" + t + "\" is not bitfield", context);
        const std::string page = c == cls.name ? "" : c + ".md";
        const std::string link = "[" + e + "](" + page + "#" + anchor("enum", e) + ")";
        return bitfield ? "BitField[" + link + "]" : link;
    }
    if (resolved) *resolved = false;
    if (report) error(cls, "Unresolved enum \"" + t + "\"", context);
    return "`" + t + "`";
}

inline std::string DocMarkdown::signature(const DocData::MethodDoc& m, const DocData::ClassDoc& cls, bool link,
                                          const std::string& kind) {
    std::string ctx = kind + " " + m.name;
    std::string s = link ? "[" + m.name + "](#" + anchor(kind, m.name) + ")" : "**" + m.name + "**";
    s += "(";
    for (std::size_t i = 0; i < m.arguments.size(); ++i) {
        const auto& a = m.arguments[i];
        if (i) s += ", ";
        s += a.name + ": " + valueType(a.type, a.enumeration, a.isBitfield, cls, ctx);
        if (!a.defaultValue.empty()) s += " = " + a.defaultValue;
    }
    if (m.qualifiers.find("vararg") != std::string::npos) s += m.arguments.empty() ? "..." : ", ...";
    s += ")";
    if (!m.qualifiers.empty()) s += " " + m.qualifiers;
    return s;
}

inline std::string DocMarkdown::deprecatedExperimental(bool dep, const std::string& depMsg, bool exp,
                                                       const std::string& expMsg, const DocData::ClassDoc& cls,
                                                       const std::string& context) {
    std::string out;
    if (dep) {
        out += "> **Deprecated:** " +
               (depMsg.empty() ? std::string("This may be changed or removed in future versions.")
                               : formatText(depMsg, cls, nullptr, context)) +
               "\n\n";
    }
    if (exp) {
        out += "> **Experimental:** " +
               (expMsg.empty() ? std::string("This may be changed or removed in future versions.")
                               : formatText(expMsg, cls, nullptr, context)) +
               "\n\n";
    }
    return out;
}

inline bool DocMarkdown::resolveCrossLink(const std::string& tag, const std::string& target,
                                          const DocData::ClassDoc& cls, const DocData::MethodDoc* method,
                                          const std::string& context, std::string& out) {
    if (tag == "param") {
        if (!method) {
            error(cls, "Argument reference \"" + target + "\" used outside of method, signal, or annotation context",
                  context);
            out = "`" + target + "`";
            return false;
        }
        bool found = false;
        if (method)
            for (const auto& a : method->arguments) found = found || a.name == target;
        if (!found) error(cls, "Unresolved parameter reference \"" + target + "\"", context);
        out = "`" + target + "`";
        return found;
    }
    if (tag == "enum") {
        bool ok = false;
        out = enumLink(target, false, cls, context, &ok, /*report=*/false);
        if (!ok) error(cls, "Unresolved enum reference \"" + target + "\"", context);
        return ok;
    }
    // "Class.name" or "name" (current class).
    std::string targetClass = cls.name, name = target;
    std::size_t dot = target.find('.');
    if (dot != std::string::npos) {
        targetClass = target.substr(0, dot);
        name = target.substr(dot + 1);
        if (name.find('.') != std::string::npos) {
            error(cls, "Bad reference \"" + target + "\"", context);
            out = "`" + target + "`";
            return false;
        }
    }
    const DocData::ClassDoc* tc = tools_.getDoc(targetClass);
    if (!tc) {
        error(cls, "Unresolved type reference \"" + targetClass + "\" in " + tag + " reference \"" + target + "\"",
              context);
        out = "`" + target + "`";
        return false;
    }
    bool ok = false;
    if (tc) {
        if (tag == "method") ok = tc->findMethod(name) != nullptr;
        else if (tag == "member") {
            const auto* p = tc->findProperty(name);
            ok = p != nullptr;
            if (p && !p->overrides.empty()) {
                error(cls, "Invalid member reference \"" + target + "\" (points to an override)", context);
                ok = false;
            }
        } else if (tag == "signal") ok = tc->findSignal(name) != nullptr;
        else if (tag == "constant") ok = tc->findConstant(name) != nullptr;
        else if (tag == "constructor")
            for (const auto& m : tc->constructors) ok = ok || m.name == name;
        else if (tag == "operator")
            for (const auto& m : tc->operators) ok = ok || m.name == name;
        else if (tag == "annotation")
            for (const auto& m : tc->annotations) ok = ok || m.name == name;
        else if (tag == "theme_item")
            for (const auto& t : tc->themeProperties) ok = ok || t.name == name;
    }
    // make_rst: constants without a class also search the global scope.
    if (!ok && tag == "constant" && dot == std::string::npos) {
        if (const auto* g = tools_.getDoc("@GlobalScope")) {
            if (g->findConstant(name)) { ok = true; targetClass = "@GlobalScope"; }
        }
    }
    if (!ok) {
        const char* what = tag == "theme_item" ? "theme property" : tag.c_str();
        error(cls, std::string("Unresolved ") + what + " reference \"" + target + "\"", context);
        out = "`" + target + "`";
        return false;
    }
    std::string label = (dot != std::string::npos ? target : name) +
                        ((tag == "method" || tag == "constructor") ? "()" : "");
    std::string page = targetClass == cls.name ? "" : targetClass + ".md";
    out = "[`" + label + "`](" + page + "#" + anchor(tag, name) + ")";
    return true;
}

inline std::string DocMarkdown::formatText(const std::string& raw, const DocData::ClassDoc& cls,
                                           const DocData::MethodDoc* method, const std::string& context) {
    static const std::set<std::string> crossTags = {"method",     "constructor", "operator", "member",
                                                    "signal",     "constant",    "enum",     "annotation",
                                                    "theme_item", "param"};
    static const std::set<std::string> admonitions = {"important", "note", "tip", "warning"};
    const std::string text = doc_detail::dedent(raw);
    std::string out;
    std::vector<std::string> open;  // formatting tag stack, for unclosed-tag errors
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t lb = text.find('[', pos);
        if (lb == std::string::npos) { out += text.substr(pos); break; }
        out += text.substr(pos, lb - pos);
        std::size_t rb = text.find(']', lb + 1);
        if (rb == std::string::npos) { out += text.substr(lb); break; }
        const std::string tagText = text.substr(lb + 1, rb - lb - 1);
        pos = rb + 1;

        std::string tag = tagText, args;
        std::size_t sp = tagText.find_first_of(" =");
        if (sp != std::string::npos) {
            tag = tagText.substr(0, sp);
            args = tagText.substr(sp + 1);
        }
        auto closeTag = [&](const std::string& t) {
            if (open.empty() || open.back() != t) {
                error(cls, "Unexpected closing tag \"[/" + t + "]\"", context);
                return;
            }
            open.pop_back();
        };
        // Verbatim regions: [code] and code blocks — no tag parsing inside.
        auto verbatimUntil = [&](const std::string& closer) {
            std::size_t end = text.find(closer, pos);
            if (end == std::string::npos) {
                error(cls, "Unclosed tag \"[" + tag + "]\"", context);
                end = text.size();
            }
            std::string body = text.substr(pos, end - pos);
            pos = end == text.size() ? end : end + closer.size();
            return body;
        };

        if (tag == "code") { out += "`" + verbatimUntil("[/code]") + "`"; continue; }
        if (tag == "codeblock" || tag == "fmscript" || tag == "cpp" || tag == "gdscript" || tag == "csharp") {
            std::string lang = tag == "codeblock" ? (args.empty() ? "" : args.substr(args.find('=') + 1)) : tag;
            if (lang.rfind("lang=", 0) == 0) lang = lang.substr(5);
            std::string body = doc_detail::dedent(verbatimUntil("[/" + tag + "]"));
            out += "\n```" + lang + "\n" + body + "\n```\n";
            continue;
        }
        if (tag == "codeblocks" || tag == "/codeblocks") continue;  // layout only
        if (tag == "lb") { out += "["; continue; }
        if (tag == "rb") { out += "]"; continue; }
        if (tag == "br") { out += "  \n"; continue; }
        if (tag == "b" || tag == "i" || tag == "u" || tag == "kbd" || tag == "center") {
            open.push_back(tag);
            out += tag == "b" ? "**" : tag == "i" ? "*" : tag == "u" ? "<u>" : tag == "kbd" ? "<kbd>" : "";
            continue;
        }
        if (tag == "/b" || tag == "/i" || tag == "/u" || tag == "/kbd" || tag == "/center") {
            std::string t = tag.substr(1);
            closeTag(t);
            out += t == "b" ? "**" : t == "i" ? "*" : t == "u" ? "</u>" : t == "kbd" ? "</kbd>" : "";
            continue;
        }
        if (tag == "url") {
            std::size_t end = text.find("[/url]", pos);
            if (end == std::string::npos) {
                error(cls, "Unclosed tag \"[url]\"", context);
                continue;
            }
            std::string inner = text.substr(pos, end - pos);
            pos = end + 6;
            std::string url = args.empty() ? inner : args;
            if (url.empty()) error(cls, "Empty [url] link", context);
            out += args.empty() ? "<" + url + ">" : "[" + inner + "](" + url + ")";
            continue;
        }
        if (admonitions.count(tag)) {
            open.push_back(tag);
            std::string title = tag;
            title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
            out += "\n> **" + title + ":** ";
            continue;
        }
        if (tag.size() > 1 && tag[0] == '/' && admonitions.count(tag.substr(1))) {
            closeTag(tag.substr(1));
            out += "\n";
            continue;
        }
        if (crossTags.count(tag)) {
            if (args.empty()) {
                error(cls, "Empty cross-reference link \"[" + tagText + "]\"", context);
                continue;
            }
            std::string link;
            resolveCrossLink(tag, args, cls, method, context, link);
            out += link;
            continue;
        }
        // Bare [ClassName] / [Type].
        if (!tagText.empty() && tagText.find(' ') == std::string::npos && tagText[0] != '/') {
            if (tools_.hasDoc(tagText)) out += classLink(tagText);
            else if (builtinTypes.count(tagText)) out += "`" + tagText + "`";
            else {
                error(cls, "Unresolved type reference \"" + tagText + "\"", context);
                out += "`" + tagText + "`";
            }
            continue;
        }
        out += "[" + tagText + "]";  // not a tag: keep literally
    }
    for (const auto& t : open) error(cls, "Unclosed tag \"[" + t + "]\"", context);
    return out;
}

inline std::string DocMarkdown::classPage(const DocData::ClassDoc& src) {
    DocData::ClassDoc c = src;
    c.sortAll();
    std::string o = "# " + c.name + "\n\n";
    // Inheritance chain (make_rst: "Inherits: A < B < C").
    if (!c.inherits.empty()) {
        std::string chain, cur = c.inherits;
        std::set<std::string> seen;
        while (!cur.empty() && !seen.count(cur)) {
            seen.insert(cur);
            chain += (chain.empty() ? "" : " < ") + (tools_.hasDoc(cur) ? classLink(cur) : "`" + cur + "`");
            const auto* p = tools_.getDoc(cur);
            cur = p ? p->inherits : "";
        }
        o += "**Inherits:** " + chain + "\n\n";
    }
    if (auto it = tools_.inheriting.find(c.name); it != tools_.inheriting.end() && !it->second.empty()) {
        std::string by;
        for (const auto& n : it->second) by += (by.empty() ? "" : ", ") + classLink(n);
        o += "**Inherited by:** " + by + "\n\n";
    }
    o += deprecatedExperimental(c.isDeprecated, c.deprecatedMessage, c.isExperimental, c.experimentalMessage, c,
                                "class");
    if (!doc_detail::strip(c.briefDescription).empty())
        o += formatText(c.briefDescription, c, nullptr, "brief description") + "\n\n";
    if (!doc_detail::strip(c.description).empty())
        o += "## Description\n\n" + formatText(c.description, c, nullptr, "description") + "\n\n";
    if (!c.tutorials.empty()) {
        o += "## Tutorials\n\n";
        for (const auto& t : c.tutorials) o += "- [" + (t.title.empty() ? t.link : t.title) + "](" + t.link + ")\n";
        o += "\n";
    }
    // ---- summary tables ----
    if (!c.properties.empty()) {
        o += "## Properties\n\n| Type | Name | Default |\n|---|---|---|\n";
        for (const auto& p : c.properties) {
            std::string ctx = "member " + p.name;
            o += "| " + valueType(p.type, p.enumeration, p.isBitfield, c, ctx) + " | [" + p.name +
                 "](#" + anchor("member", p.name) + ")" + (p.overrides.empty() ? "" : " (overrides " + p.overrides + ")") +
                 " | " + (p.defaultValue.empty() ? "" : "`" + p.defaultValue + "`") + " |\n";
        }
        o += "\n";
    }
    if (!c.methods.empty()) {
        o += "## Methods\n\n| Returns | Signature |\n|---|---|\n";
        for (const auto& m : c.methods)
            o += "| " + valueType(m.returnType, m.returnEnum, m.returnIsBitfield, c, "method " + m.name) + " | " +
                 signature(m, c, true, "method") + " |\n";
        o += "\n";
    }
    // ---- detailed sections ----
    if (!c.signals.empty()) {
        o += "## Signals\n\n";
        for (const auto& s : c.signals) {
            std::string ctx = "signal " + s.name;
            o += "<a id=\"" + anchor("signal", s.name) + "\"></a>\n### " + signature(s, c, false, "signal") + "\n\n";
            o += deprecatedExperimental(s.isDeprecated, s.deprecatedMessage, s.isExperimental, s.experimentalMessage,
                                        c, ctx);
            o += formatText(s.description, c, &s, ctx) + "\n\n";
        }
    }
    if (!c.constants.empty()) {
        o += "## Constants\n\n";
        std::string lastEnum = "\x01";
        for (const auto& k : c.constants) {
            if (k.enumeration != lastEnum) {
                lastEnum = k.enumeration;
                if (!k.enumeration.empty()) {
                    auto e = c.enums.find(k.enumeration);
                    o += "<a id=\"" + anchor("enum", k.enumeration) + "\"></a>\n### " +
                         std::string(e != c.enums.end() && e->second.isBitfield ? "flags " : "enum ") +
                         k.enumeration + "\n\n";
                    if (e != c.enums.end() && !e->second.description.empty())
                        o += formatText(e->second.description, c, nullptr, "enum " + k.enumeration) + "\n\n";
                }
            }
            std::string ctx = "constant " + k.name;
            o += "<a id=\"" + anchor("constant", k.name) + "\"></a>\n- **" + k.name + "** = `" +
                 (k.isValueValid ? k.value : "platform-dependent") + "`";
            std::string d = formatText(k.description, c, nullptr, ctx);
            o += d.empty() ? "\n" : " — " + d + "\n";
            o += deprecatedExperimental(k.isDeprecated, k.deprecatedMessage, k.isExperimental, k.experimentalMessage,
                                        c, ctx);
        }
        o += "\n";
    }
    if (!c.properties.empty()) {
        o += "## Property Descriptions\n\n";
        for (const auto& p : c.properties) {
            if (!p.overrides.empty()) continue;
            std::string ctx = "member " + p.name;
            o += "<a id=\"" + anchor("member", p.name) + "\"></a>\n### " + p.name + ": " +
                 valueType(p.type, p.enumeration, p.isBitfield, c, ctx) +
                 (p.defaultValue.empty() ? "" : " = `" + p.defaultValue + "`") + "\n\n";
            if (!p.setter.empty() || !p.getter.empty())
                o += "*Setter:* `" + (p.setter.empty() ? "-" : p.setter) + "` · *Getter:* `" +
                     (p.getter.empty() ? "-" : p.getter) + "`\n\n";
            o += deprecatedExperimental(p.isDeprecated, p.deprecatedMessage, p.isExperimental, p.experimentalMessage,
                                        c, ctx);
            std::string d = formatText(p.description, c, nullptr, ctx);
            o += (d.empty() ? "*No description yet.*" : d) + "\n\n";
        }
    }
    if (!c.methods.empty()) {
        o += "## Method Descriptions\n\n";
        for (const auto& m : c.methods) {
            std::string ctx = "method " + m.name;
            o += "<a id=\"" + anchor("method", m.name) + "\"></a>\n### " +
                 valueType(m.returnType, m.returnEnum, m.returnIsBitfield, c, ctx) + " " +
                 signature(m, c, false, "method") + "\n\n";
            o += deprecatedExperimental(m.isDeprecated, m.deprecatedMessage, m.isExperimental, m.experimentalMessage,
                                        c, ctx);
            std::string d = formatText(m.description, c, &m, ctx);
            o += (d.empty() ? "*No description yet.*" : d) + "\n\n";
        }
    }
    return o;
}

inline std::string DocMarkdown::indexPage() const {
    std::map<std::string, std::vector<const DocData::ClassDoc*>> groups;
    for (const auto& [n, c] : tools_.classes) groups[c.apiType.empty() ? "core" : c.apiType].push_back(&c);
    std::string o = "# FM Engine class reference\n\n"
                    "Generated by `fm_doctool` from the engine's reflection data; descriptions live in "
                    "`docs/classes/*.xml`.\n\n";
    for (const auto& [g, list] : groups) {
        std::string title = g;
        title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
        o += "## " + title + "\n\n";
        for (const auto* c : list) {
            std::string brief = doc_detail::strip(c->briefDescription);
            std::size_t nl = brief.find('\n');
            if (nl != std::string::npos) brief = brief.substr(0, nl);
            o += "- [" + c->name + "](" + c->name + ".md)" + (brief.empty() ? "" : " — " + brief) + "\n";
        }
        o += "\n";
    }
    return o;
}

} // namespace fm
