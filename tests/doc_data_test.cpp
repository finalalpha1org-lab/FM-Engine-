// FM class-reference system tests — port of Godot's doc pipeline:
//   core/doc_data.h + editor/doc/doc_tools.cpp  -> engine/core/DocData.h
//   doc/tools/doc_status.py                     -> DocStatusReport
//   doc/tools/make_rst.py (BBCode, crosslinks)   -> engine/editor/DocMarkdown.h
//   main.cpp --doctool                          -> engine/editor/DocGenerator.h
// plus the XMLParser entity-unescape fix (Godot String::xml_unescape).
#include <core/DocData.h>
#include <core/XMLParser.h>
#include <editor/DocGenerator.h>
#include <editor/DocMarkdown.h>
#include <scripting/ClassDB.h>
#include <scripting/Flow.h>
#include <scripting/ScriptInterpreter.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace fm;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name)                                                          \
    do {                                                                           \
        if (cond) { ++g_pass; }                                                    \
        else { ++g_fail; std::printf("FAIL: %s (line %d)\n", name, __LINE__); }    \
    } while (0)

static bool has(const std::string& s, const std::string& sub) { return s.find(sub) != std::string::npos; }
static bool anyHas(const std::vector<std::string>& v, const std::string& sub) {
    for (const auto& s : v)
        if (has(s, sub)) return true;
    return false;
}

static DocData::MethodDoc method(const std::string& name, std::vector<std::pair<std::string, std::string>> args = {},
                                 const std::string& ret = "void") {
    DocData::MethodDoc m;
    m.name = name;
    m.returnType = ret;
    for (auto& [n, t] : args) {
        DocData::ArgumentDoc a;
        a.name = n;
        a.type = t;
        m.arguments.push_back(a);
    }
    return m;
}
static DocData::PropertyDoc prop(const std::string& name, const std::string& type, const std::string& def = "") {
    DocData::PropertyDoc p;
    p.name = name;
    p.type = type;
    p.defaultValue = def;
    return p;
}
static DocData::ConstantDoc constant(const std::string& name, const std::string& value, const std::string& en = "") {
    DocData::ConstantDoc k;
    k.name = name;
    k.value = value;
    k.enumeration = en;
    return k;
}

// A small documented class used by several tests.
static DocData::ClassDoc sampleNode() {
    DocData::ClassDoc c;
    c.name = "Node3D";
    c.inherits = "Object";
    c.apiType = "core";
    c.briefDescription = "A 3D object with a transform.";
    c.description = "Use [member position] and [method translate]. See also [Object] & <b>.";
    c.tutorials.push_back({"https://fm.dev/3d", "3D basics"});
    auto t = method("translate", {{"offset", "Vec3"}});
    t.description = "Moves by [param offset].";
    c.methods.push_back(t);
    auto r = method("rotate", {{"axis", "Vec3"}, {"angle", "float"}});
    r.arguments[1].defaultValue = "0.0";
    c.methods.push_back(r);
    auto p = prop("position", "Vec3", "Vec3(0, 0, 0)");
    p.setter = "set_position";
    p.getter = "get_position";
    p.description = "Local position.";
    c.properties.push_back(p);
    auto s = method("moved");
    s.description = "Emitted after [method translate].";
    c.signals.push_back(s);
    c.constants.push_back(constant("AXIS_X", "0", "Axis"));
    c.constants.push_back(constant("AXIS_Y", "1", "Axis"));
    c.enums["Axis"].description = "Axes.";
    return c;
}

static DocTools sampleTools() {
    DocTools t;
    DocData::ClassDoc obj;
    obj.name = "Object";
    obj.briefDescription = "Base class.";
    obj.description = "Everything inherits [Object].";
    obj.methods.push_back(method("free"));
    t.addDoc(obj);
    t.addDoc(sampleNode());
    return t;
}

// ===========================================================================
static void testXmlEntities() {
    CHECK(xmlUnescape("a &lt;b&gt; &amp; &quot;c&quot; &apos;d&apos;") == "a <b> & \"c\" 'd'", "named entities");
    CHECK(xmlUnescape("&#65;&#x42;&#x3c;") == "AB<", "numeric entities");
    CHECK(xmlUnescape("&#x20AC;") == "\xE2\x82\xAC", "numeric entity -> UTF-8");
    CHECK(xmlUnescape("&bogus; &amp") == "&bogus; &amp", "invalid/unterminated kept literal");
    CHECK(xmlEscape("<a & \"b\">") == "&lt;a &amp; &quot;b&quot;&gt;", "escape");
    CHECK(xmlEscape("\"q\"", false) == "\"q\"", "escape without quotes");
    CHECK(xmlUnescape(xmlEscape("x<&>'\"y")) == "x<&>'\"y", "escape/unescape round trip");

    std::string xml = "<r a=\"1 &lt; 2\"><t>x &amp; y</t><![CDATA[&amp;]]></r>";
    XMLParser p;
    p.openBuffer(std::vector<std::uint8_t>(xml.begin(), xml.end()));
    std::string attr, text, cdata;
    while (p.read() == XMLParser::OK) {
        if (p.getNodeType() == XMLParser::NODE_ELEMENT && p.getNodeName() == "r")
            attr = p.getNamedAttributeValueSafe("a");
        else if (p.getNodeType() == XMLParser::NODE_TEXT) text += p.getNodeData();
        else if (p.getNodeType() == XMLParser::NODE_CDATA) cdata += p.getNodeData();
    }
    CHECK(attr == "1 < 2", "parser unescapes attributes");
    CHECK(text == "x & y", "parser unescapes text");
    CHECK(cdata == "&amp;", "CDATA stays literal");
}

static void testHelpers() {
    using namespace doc_detail;
    CHECK(naturalCaseCmp("item2", "item10") < 0, "natural: numbers by value");
    CHECK(naturalCaseCmp("Alpha", "beta") < 0, "natural: A < b");
    CHECK(naturalCaseCmp("abc", "abc") == 0, "natural: equal");
    // Godot naturalcasecmp_to is case-sensitive (@GlobalScope lists IP before Input).
    CHECK(naturalCaseCmp("IP", "Input") < 0 && naturalCaseCmp("B", "a") < 0, "natural: case-sensitive");
    CHECK(naturalNoCaseCmp("Input", "IP") < 0 && naturalNoCaseCmp("abc", "ABC") == 0, "natural no-case");
    CHECK(naturalCaseCmp("x007", "x7") == 0 && naturalCaseCmp("v1", "va") < 0, "leading zeros; digits first");
    CHECK(naturalCaseCmp(".hidden", "a") < 0 && naturalCaseCmp("a", ".b") > 0, "leading dot first");
    CHECK(naturalCaseCmp("ab", "abc") < 0 && naturalCaseCmp("abc", "ab") > 0, "prefix shorter first");
    CHECK(strip("  \n x \t") == "x", "strip");
    CHECK(dedent("\n\t\tLine one.\n\t\t\tIndented.\n\t") == "Line one.\n\tIndented.", "dedent keeps relative indent");
}

static void testSorting() {
    DocData::ClassDoc c;
    c.methods = {method("b10"), method("B2"), method("a")};
    // Constructors: default first, then copy, then by first argument type.
    c.name = "Vec3";
    c.constructors = {method("Vec3", {{"x", "float"}, {"y", "float"}, {"z", "float"}}, "Vec3"),
                      method("Vec3", {{"a_from", "Vec3"}}, "Vec3"), method("Vec3", {}, "Vec3"),
                      method("Vec3", {{"b", "Vec2"}}, "Vec3")};
    // Same-named operators: by argument count, then first argument type
    // (Godot MethodDoc::operator<); different names: natural order.
    c.operators = {method("operator -", {{"r", "Vec3"}}), method("operator -"),
                   method("operator -", {{"r", "Color"}}), method("operator *", {{"r", "float"}})};
    c.properties = {prop("z", "float"), prop("A", "float"), prop("b", "float"), prop("Z", "float")};
    c.constants = {constant("Z", "0"), constant("A", "1")};
    c.sortAll();
    CHECK(c.methods[0].name == "B2" && c.methods[1].name == "a" && c.methods[2].name == "b10",
          "methods natural case-sensitive");
    CHECK(c.constructors[0].arguments.empty(), "default constructor first");
    CHECK(c.constructors[1].arguments.size() == 1 && c.constructors[1].arguments[0].type == "Vec3",
          "copy constructor second (even though another argument name sorts first)");
    CHECK(c.constructors[2].arguments[0].name == "b" && c.constructors[3].arguments[0].name == "x",
          "other constructors by first argument");
    CHECK(c.operators[0].name == "operator *", "operators by name first");
    CHECK(c.operators[1].arguments.empty(), "unary operator before binary");
    CHECK(c.operators[2].arguments[0].type == "Color" && c.operators[3].arguments[0].type == "Vec3",
          "binary operators by first argument type");
    CHECK(c.properties[0].name == "A" && c.properties[1].name == "Z" && c.properties[3].name == "z",
          "properties sorted (case-sensitive)");
    CHECK(c.constants[0].name == "Z", "constants keep declaration order");
}

static void testXmlRoundTrip() {
    DocData::ClassDoc c = sampleNode();
    c.isDeprecated = true;
    c.deprecatedMessage = "Use [Node3D] v2 & friends.";
    c.methods[0].qualifiers = "const";
    c.methods[0].errorsReturned = {1, 7};
    c.constructors.push_back(method("Node3D"));
    c.operators.push_back(method("operator ==", {{"right", "Node3D"}}, "bool"));
    DocData::ThemeItemDoc ti;
    ti.name = "outline_color";
    ti.type = "Color";
    ti.dataType = "color";
    ti.defaultValue = "Color(0, 0, 0, 1)";
    ti.description = "Outline.";
    c.themeProperties.push_back(ti);
    c.annotations.push_back(method("@export_range", {{"min", "float"}}));
    c.constants[1].isValueValid = false;
    c.constants[1].value = "platform-dependent";

    std::string xml = DocTools::toXml(c);
    CHECK(has(xml, "<?xml version=\"1.0\" encoding=\"UTF-8\" ?>"), "xml declaration");
    CHECK(has(xml, "xsi:noNamespaceSchemaLocation=\"../class.xsd\""), "schema location");
    CHECK(has(xml, "<class name=\"Node3D\" inherits=\"Object\""), "class element");
    CHECK(has(xml, "&amp; &lt;b&gt;"), "description escaped");
    CHECK(has(xml, "deprecated=\"Use [Node3D] v2 &amp; friends.\""), "attribute escaped");

    DocTools t;
    std::string err;
    int n = t.loadXml(xml, &err);
    CHECK(n == 1, "loadXml returns 1");
    const auto* r = t.getDoc("Node3D");
    CHECK(r != nullptr, "class loaded");
    if (!r) return;
    CHECK(r->inherits == "Object" && r->apiType == "core", "inherits/api_type");
    CHECK(r->briefDescription == c.briefDescription, "brief round trip");
    CHECK(r->description == c.description, "description round trip (entities)");
    CHECK(r->isDeprecated && r->deprecatedMessage == c.deprecatedMessage, "deprecated round trip");
    CHECK(r->tutorials.size() == 1 && r->tutorials[0].title == "3D basics" && r->tutorials[0].link == "https://fm.dev/3d",
          "tutorial round trip");
    const auto* m = r->findMethod("translate");
    CHECK(m && m->qualifiers == "const" && m->arguments.size() == 1 && m->arguments[0].type == "Vec3",
          "method round trip");
    CHECK(m && m->errorsReturned.size() == 2 && m->errorsReturned[1] == 7, "returns_error round trip");
    CHECK(m && m->description == "Moves by [param offset].", "method description");
    const auto* rot = r->findMethod("rotate");
    CHECK(rot && rot->arguments[1].defaultValue == "0.0", "argument default");
    const auto* p = r->findProperty("position");
    CHECK(p && p->setter == "set_position" && p->getter == "get_position" && p->defaultValue == "Vec3(0, 0, 0)",
          "member round trip");
    CHECK(r->findSignal("moved") != nullptr, "signal round trip");
    CHECK(r->constants.size() == 2 && r->constants[0].enumeration == "Axis", "constants with enum");
    CHECK(!r->constants[1].isValueValid, "platform-dependent constant");
    CHECK(r->enums.count("Axis") == 1, "enum registered");
    CHECK(r->constructors.size() == 1 && r->operators.size() == 1 && r->operators[0].returnType == "bool",
          "constructors/operators round trip");
    CHECK(r->themeProperties.size() == 1 && r->themeProperties[0].dataType == "color" &&
              r->themeProperties[0].description == "Outline.",
          "theme item round trip");
    CHECK(r->annotations.size() == 1 && r->annotations[0].name == "@export_range", "annotation round trip");
    // Stable: serialise again and compare byte-for-byte.
    CHECK(DocTools::toXml(*r) == xml, "toXml(loadXml(x)) == x");
}

static void testMultilineStable() {
    // Regression: text-node leading whitespace was dropped by XMLParser, so
    // multi-line blocks gained indentation on every save/load cycle.
    DocData::ClassDoc c;
    c.name = "Multi";
    c.description = "First line.\n[codeblock]\nif x:\n\tindented()\n[/codeblock]\nLast line.";
    c.methods.push_back(method("f"));
    c.methods[0].description = "One.\nTwo.";
    std::string x1 = DocTools::toXml(c);
    DocTools t1;
    t1.loadXml(x1);
    CHECK(t1.getDoc("Multi") && t1.getDoc("Multi")->description == c.description, "multi-line description exact");
    CHECK(t1.getDoc("Multi") && t1.getDoc("Multi")->methods[0].description == "One.\nTwo.", "multi-line method text");
    std::string x2 = DocTools::toXml(*t1.getDoc("Multi"));
    DocTools t2;
    t2.loadXml(x2);
    CHECK(x1 == x2 && DocTools::toXml(*t2.getDoc("Multi")) == x1, "save/load/save is a fixed point");

    // XMLParser: text keeps leading whitespace; EOF ends read loops.
    std::string xml = "<a>\n\t\tx\n\t\ty\n\t</a>";
    XMLParser p;
    p.openBuffer(std::vector<std::uint8_t>(xml.begin(), xml.end()));
    std::string text;
    int reads = 0;
    XMLParser::Error e;
    while ((e = p.read()) == XMLParser::OK && reads < 50) {
        ++reads;
        if (p.getNodeType() == XMLParser::NODE_TEXT) text = p.getNodeData();
    }
    CHECK(text == "\n\t\tx\n\t\ty\n\t", "text node verbatim");
    CHECK(e == XMLParser::FILE_EOF && reads == 3, "read() returns FILE_EOF at end");
    CHECK(p.read() == XMLParser::FILE_EOF && p.getNodeType() == XMLParser::NODE_NONE, "EOF is sticky");

    // DOCTYPE with an internal subset is skipped as one declaration.
    std::string dt = "<!DOCTYPE c [ <!ENTITY e \"v\"> ]><c><skip><x><y/></x>t</skip><keep/></c>";
    XMLParser q;
    q.openBuffer(std::vector<std::uint8_t>(dt.begin(), dt.end()));
    q.read();
    CHECK(q.getNodeType() == XMLParser::NODE_UNKNOWN, "doctype node");
    q.read();
    CHECK(q.getNodeType() == XMLParser::NODE_ELEMENT && q.getNodeName() == "c", "element after internal subset");
    // skipSection (Godot skip_section) jumps over a whole subtree.
    q.read();
    CHECK(q.getNodeName() == "skip", "on <skip>");
    q.skipSection();
    CHECK(q.getNodeType() == XMLParser::NODE_ELEMENT_END && q.getNodeName() == "skip", "skipSection ends on </skip>");
    q.read();
    CHECK(q.getNodeType() == XMLParser::NODE_ELEMENT && q.getNodeName() == "keep", "next sibling after skip");
}

static void testLoadErrors() {
    DocTools t;
    std::string err;
    CHECK(t.loadXml("<class name=\"A\"><description>x</description>", &err) == -1, "unterminated class fails");
    CHECK(has(err, "unterminated"), "unterminated error message");
    err.clear();
    CHECK(t.loadXml("<class><brief_description/></class>", &err) == -1, "class without name fails");
    err.clear();
    CHECK(t.loadXml("<nothing/>", &err) == 0 && has(err, "no <class>"), "no class element reported");
    CHECK(t.classes.empty(), "nothing added on errors");
}

static void testInheritanceIndex() {
    DocTools t = sampleTools();
    DocData::ClassDoc a;
    a.name = "Camera3D";
    a.inherits = "Node3D";
    t.addDoc(a);
    CHECK(t.inheriting["Node3D"].count("Camera3D") == 1, "inheriting map");
    a.inherits = "Object";
    t.addDoc(a);  // re-parent
    CHECK(t.inheriting.count("Node3D") == 0 && t.inheriting["Object"].count("Camera3D"), "re-add updates index");
    CHECK(t.removeDoc("Camera3D") && !t.hasDoc("Camera3D"), "removeDoc");
    CHECK(t.inheriting["Object"].count("Camera3D") == 0, "remove unlinks");
    CHECK(!t.removeDoc("Missing"), "remove missing");
}

static void testMerge() {
    // Fresh skeleton (from reflection): no prose, one method renamed, one new.
    DocTools gen;
    DocData::ClassDoc c;
    c.name = "Node3D";
    c.inherits = "Object";
    c.methods = {method("translate", {{"offset", "Vec3"}}), method("look_at", {{"target", "Vec3"}})};
    c.properties = {prop("position", "Vec3", "Vec3(0, 0, 0)"), prop("scale", "Vec3", "Vec3(1, 1, 1)")};
    c.signals = {method("moved")};
    c.constants = {constant("AXIS_X", "0", "Axis"), constant("AXIS_Z", "2", "Axis")};
    c.enums["Axis"];
    c.constructors = {method("Node3D"), method("Node3D", {{"a", "float"}, {"b", "Vec3"}})};
    gen.addDoc(c);
    DocData::ClassDoc newer;
    newer.name = "Brand New";
    gen.addDoc(newer);

    DocTools old = sampleTools();
    auto& on = old.classes["Node3D"];
    on.constructors = {method("Node3D"), method("Node3D", {{"b", "Vec3"}, {"a", "float"}})};
    on.constructors[0].description = "Default.";
    on.constructors[1].description = "From parts.";
    on.constants[0].description = "X axis.";
    on.methods[0].isDeprecated = true;
    on.methods[0].deprecatedMessage = "old";
    on.methods[0].keywords = "move";

    gen.mergeFrom(old);
    const auto& m = gen.classes["Node3D"];
    CHECK(m.briefDescription == "A 3D object with a transform.", "merge keeps brief");
    CHECK(has(m.description, "[member position]"), "merge keeps description");
    CHECK(m.tutorials.size() == 1, "merge keeps tutorials");
    CHECK(m.findMethod("translate")->description == "Moves by [param offset].", "merge keeps method prose");
    CHECK(m.findMethod("translate")->isDeprecated && m.findMethod("translate")->deprecatedMessage == "old",
          "merge keeps deprecated");
    CHECK(m.findMethod("translate")->keywords == "move", "merge keeps keywords");
    CHECK(m.findMethod("look_at") && m.findMethod("look_at")->description.empty(), "new method stays empty");
    CHECK(m.findMethod("rotate") == nullptr, "removed method dropped");
    CHECK(m.findProperty("position")->description == "Local position.", "merge keeps member prose");
    CHECK(m.findProperty("position")->setter.empty(), "skeleton wins for non-prose fields");
    CHECK(m.findSignal("moved")->description == "Emitted after [method translate].", "merge keeps signal prose");
    CHECK(m.findConstant("AXIS_X")->description == "X axis.", "merge keeps constant prose");
    CHECK(m.findConstant("AXIS_Z")->description.empty(), "new constant empty");
    CHECK(m.enums.at("Axis").description == "Axes.", "merge keeps enum prose");
    CHECK(m.constructors[0].description == "Default.", "default ctor merged");
    CHECK(m.constructors[1].description == "From parts.", "ctor merged by argument-type multiset");
    CHECK(gen.classes["Brand New"].description.empty(), "new class untouched");
}

static void testStatus() {
    DocTools t = sampleTools();
    DocData::ClassDoc u;
    u.name = "Undocumented";
    u.methods = {method("a"), method("b")};
    u.methods[1].isExperimental = true;  // counts as described
    t.addDoc(u);
    auto r = DocStatusReport::build(t);
    CHECK(r.classes.size() == 3, "one status per class");
    const DocClassStatus* node = nullptr;
    const DocClassStatus* und = nullptr;
    for (const auto& s : r.classes) {
        if (s.name == "Node3D") node = &s;
        if (s.name == "Undocumented") und = &s;
    }
    CHECK(node && node->hasBrief && node->hasDescription, "Node3D brief+desc");
    CHECK(node && node->progress.at("methods").described == 1 && node->progress.at("methods").total == 2,
          "methods 1/2");
    CHECK(node && node->progress.at("constants").described == 0 && node->progress.at("constants").total == 2,
          "constants 0/2");
    // Node3D: (10+10) + methods 1/2 + members 1/1 + signals 1/1 + consts 0/2 = 23/26
    CHECK(node && node->overall().described == 23 && node->overall().total == 26, "weighted overall");
    CHECK(node && node->overall().percent() == 88, "overall percent");
    CHECK(und && und->progress.at("methods").described == 1, "experimental counts as described");
    CHECK(und && !und->isOk() && und->overall().percent() == 4, "undocumented percent");
    CHECK(r.total.progress.at("methods").total == 5, "total methods");
    CHECK(!r.total.hasBrief, "total brief requires all");
    std::string table = r.table();
    CHECK(has(table, "Node3D") && has(table, "MISSING") && has(table, "Total") && has(table, "88%"), "status table");
    CHECK(DocProgress{}.percent() == 100 && DocProgress{}.isOk(), "empty progress is OK");
}

static void testMarkdown() {
    DocTools t = sampleTools();
    DocMarkdown md(t);
    const auto& node = t.classes["Node3D"];
    std::string page = md.classPage(node);
    CHECK(md.errors().empty(), "sample page has no errors");
    for (const auto& e : md.errors()) std::printf("  unexpected: %s\n", e.c_str());
    CHECK(has(page, "# Node3D"), "title");
    CHECK(has(page, "**Inherits:** [Object](Object.md)"), "inheritance chain");
    CHECK(has(page, "[`position`](#member-position)"), "member crosslink");
    CHECK(has(page, "[`translate()`](#method-translate)"), "method crosslink");
    CHECK(has(page, "`offset`"), "param reference");
    CHECK(has(page, "& <b>"), "plain text kept");
    CHECK(has(page, "## Tutorials") && has(page, "[3D basics](https://fm.dev/3d)"), "tutorials");
    CHECK(has(page, "| [Vec3](") || has(page, "`Vec3`"), "type in property table");
    CHECK(has(page, "### enum Axis"), "enum heading");
    CHECK(has(page, "**AXIS_X** = `0`"), "constant line");
    CHECK(has(page, "*Setter:* `set_position`"), "setter/getter");
    CHECK(has(page, "<a id=\"method-rotate\"></a>") && has(page, "*No description yet.*"),
          "anchor + missing description marker");
    CHECK(has(page, "angle: `float` = 0.0"), "argument default in signature");
    std::string objPage = md.classPage(t.classes["Object"]);
    CHECK(has(objPage, "**Inherited by:** [Node3D](Node3D.md)"), "inherited by");

    // Formatting tags.
    md.clearErrors();
    std::string f = md.formatText("[b]bold[/b] [i]it[/i] [code][member x][/code] [lb]x[rb] [kbd]Ctrl[/kbd]", node);
    CHECK(f == "**bold** *it* `[member x]` [x] <kbd>Ctrl</kbd>", "formatting tags");
    CHECK(md.errors().empty(), "code is verbatim (no crosslink error)");
    f = md.formatText("[url=https://a.b]site[/url] [url]https://c.d[/url]", node);
    CHECK(f == "[site](https://a.b) <https://c.d>", "url tags");
    f = md.formatText("[codeblock lang=fmscript]\nlet x = 1\n[/codeblock]", node);
    CHECK(has(f, "```fmscript\nlet x = 1\n```"), "codeblock with lang");
    f = md.formatText("[note]Careful.[/note]", node);
    CHECK(has(f, "> **Note:** Careful."), "admonition");
    f = md.formatText("[method Object.free] [constant AXIS_Y] [enum Axis] [signal moved]", node);
    CHECK(has(f, "(Object.md#method-free)"), "cross-class method link");
    CHECK(has(f, "#constant-AXIS_Y") && has(f, "#enum-Axis") && has(f, "#signal-moved"), "other crosslinks");
    CHECK(md.errors().empty(), "valid links produce no errors");

    // Validation (make_rst errors).
    md.clearErrors();
    md.formatText("[method nope] [member Object.ghost] [param zzz] [Unknown] [method] [constant A.B.C]", node,
                  &node.methods[0], "method translate");
    const auto& errs = md.errors();
    CHECK(anyHas(errs, "Unresolved method reference \"nope\""), "unresolved method");
    CHECK(anyHas(errs, "Unresolved member reference \"Object.ghost\""), "unresolved member");
    CHECK(anyHas(errs, "Unresolved parameter reference \"zzz\""), "unresolved param");
    CHECK(anyHas(errs, "Unresolved type reference \"Unknown\""), "unresolved type");
    CHECK(anyHas(errs, "Empty cross-reference"), "empty link");
    CHECK(anyHas(errs, "Bad reference \"A.B.C\""), "too many dots");
    CHECK(anyHas(errs, "Node3D.xml:") && anyHas(errs, "in method translate"), "error context");
    md.clearErrors();
    md.formatText("[b]open [i]x[/b]", node);
    CHECK(anyHas(md.errors(), "Unexpected closing tag") && anyHas(md.errors(), "Unclosed tag"), "tag balance");
    md.clearErrors();
    md.formatText("[code]never closed", node);
    CHECK(anyHas(md.errors(), "Unclosed tag \"[code]\""), "unclosed code");

    // Override members are not valid link targets; @GlobalScope fallback.
    DocTools t2 = sampleTools();
    auto ov = prop("position", "Vec3", "Vec3(1, 0, 0)");
    ov.overrides = "Node3D";
    DocData::ClassDoc cam;
    cam.name = "Camera3D";
    cam.inherits = "Node3D";
    cam.properties.push_back(ov);
    t2.addDoc(cam);
    DocData::ClassDoc g;
    g.name = "@GlobalScope";
    g.constants.push_back(constant("PI", "3.14159"));
    t2.addDoc(g);
    DocMarkdown md2(t2);
    md2.formatText("[member Camera3D.position]", t2.classes["Node3D"]);
    CHECK(anyHas(md2.errors(), "points to an override"), "override member link invalid");
    md2.clearErrors();
    std::string pi = md2.formatText("[constant PI]", t2.classes["Node3D"]);
    CHECK(md2.errors().empty() && has(pi, "@GlobalScope.md#constant-PI"), "@GlobalScope constant fallback");
    std::string camPage = md2.classPage(t2.classes["Camera3D"]);
    CHECK(has(camPage, "(overrides Node3D)") && !has(camPage, "<a id=\"member-position\">"),
          "overrides listed, not described");
    CHECK(has(camPage, "[Node3D](Node3D.md) < [Object](Object.md)"), "full inheritance chain");

    // Deprecated / experimental notices + unresolved types in signatures.
    DocData::ClassDoc d;
    d.name = "Old";
    d.isExperimental = true;
    auto dm = method("f", {{"x", "Mystery"}});
    dm.isDeprecated = true;
    dm.deprecatedMessage = "Use [method g].";
    d.methods.push_back(dm);
    d.methods.push_back(method("g"));
    t2.addDoc(d);
    DocMarkdown md3(t2);
    std::string oldPage = md3.classPage(t2.classes["Old"]);
    CHECK(has(oldPage, "> **Experimental:** This may be changed"), "experimental notice");
    CHECK(has(oldPage, "> **Deprecated:** Use [`g()`](#method-g)."), "deprecated message formatted");
    CHECK(anyHas(md3.errors(), "Unresolved type \"Mystery\""), "unresolved argument type");
    std::string idx = md3.indexPage();
    CHECK(has(idx, "# FM Engine class reference") && has(idx, "[Node3D](Node3D.md) — A 3D object"), "index page");
}

static void testTypeAndEnumLinks() {
    DocTools t = sampleTools();
    DocData::ClassDoc g;
    g.name = "@GlobalScope";
    g.constants = {constant("OK", "0", "Error"), constant("FAILED", "1", "Error"),
                   constant("TYPE_NIL", "0", "Variant.Type"), constant("KEY_MASK_SHIFT", "1", "KeyModifierMask")};
    g.constants[3].isBitfield = true;
    g.enums["Error"];
    g.enums["Variant.Type"];
    g.enums["KeyModifierMask"].isBitfield = true;
    t.addDoc(g);
    DocData::ClassDoc arr;
    arr.name = "Array";
    t.addDoc(arr);
    DocData::ClassDoc dict;
    dict.name = "Dictionary";
    t.addDoc(dict);

    DocData::ClassDoc c;
    c.name = "Saver";
    auto m = method("save", {{"nodes", "Node3D[]"}, {"meta", "Dictionary[String, Node3D]"}, {"buf", "uint8_t*"}},
                    "int");
    m.returnEnum = "Error";
    m.arguments[0].defaultValue = "[]";
    auto axis = method("pick", {{"a", "int"}}, "int");
    axis.arguments[0].enumeration = "Node3D.Axis";
    axis.returnEnum = "Variant.Type";
    auto mods = method("mods", {}, "int");
    mods.returnEnum = "KeyModifierMask";
    mods.returnIsBitfield = true;
    auto badBits = method("bad_bits", {}, "int");
    badBits.returnEnum = "Error";
    badBits.returnIsBitfield = true;
    auto badEnum = method("bad_enum", {}, "int");
    badEnum.returnEnum = "Node3D.Nope";
    c.methods = {m, axis, mods, badBits, badEnum};
    t.addDoc(c);

    DocMarkdown md(t);
    std::string page = md.classPage(t.classes["Saver"]);
    CHECK(has(page, "[Array](Array.md)[[Node3D](Node3D.md)]"), "typed array link");
    CHECK(has(page, "[Dictionary](Dictionary.md)[`String`, [Node3D](Node3D.md)]"), "typed dictionary link");
    CHECK(has(page, "buf: `uint8_t*`"), "pointer type not linked");
    CHECK(has(page, "[Error](@GlobalScope.md#enum-Error)"), "bare enum falls back to @GlobalScope");
    CHECK(has(page, "[Axis](Node3D.md#enum-Axis)"), "Class.Enum link");
    CHECK(has(page, "[Variant.Type](@GlobalScope.md#enum-Variant-Type)"), "Variant enum lives in @GlobalScope");
    CHECK(has(page, "BitField[[KeyModifierMask](@GlobalScope.md#enum-KeyModifierMask)]"), "bitfield enum");
    CHECK(anyHas(md.errors(), "Enum \"Error\" is not bitfield"), "bitfield mismatch reported");
    CHECK(anyHas(md.errors(), "Unresolved enum \"Node3D.Nope\""), "unresolved enum type");
    CHECK(!anyHas(md.errors(), "uint8_t"), "pointer types never reported");
    CHECK(md.errors().size() == 2, "only the two intended errors");
    for (const auto& e : md.errors()) std::printf("  info: %s\n", e.c_str());

    md.clearErrors();
    std::string f = md.formatText("[enum Error] [enum Node3D.Axis] [constant OK] [param x]", t.classes["Saver"]);
    CHECK(has(f, "@GlobalScope.md#enum-Error") && has(f, "Node3D.md#enum-Axis"), "[enum] crosslinks");
    CHECK(has(f, "@GlobalScope.md#constant-OK"), "[constant] via @GlobalScope");
    CHECK(anyHas(md.errors(), "used outside of method, signal, or annotation context"), "[param] outside method");
    md.clearErrors();
    md.formatText("[method Ghost.run] [enum Ghost.Mode]", t.classes["Saver"]);
    CHECK(anyHas(md.errors(), "Unresolved type reference \"Ghost\" in method reference \"Ghost.run\""),
          "unknown class in crosslink");
    CHECK(anyHas(md.errors(), "Unresolved enum reference \"Ghost.Mode\""), "unknown enum crosslink");
}

// Optional: FM_GODOT_DOC=dir1:dir2... (Godot doc/classes, modules/*/doc_classes)
// loads Godot's own class reference, checks byte-identical re-serialisation
// and renders every page.
static void testGodotCorpus() {
    const char* env = std::getenv("FM_GODOT_DOC");
    if (!env || !*env) {
        std::printf("  (FM_GODOT_DOC not set: skipping Godot corpus check)\n");
        return;
    }
    DocTools t;
    std::stringstream dirs(env);
    std::string dir, err;
    std::size_t identical = 0, files = 0;
    std::vector<std::string> mismatched;
    while (std::getline(dirs, dir, ':')) {
        DocTools one;
        CHECK(one.loadClasses(dir, &err) > 0, "corpus dir loads");
        for (const auto& [name, c] : one.classes) {
            std::ifstream in(std::filesystem::path(dir) / (name + ".xml"), std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            const std::string a = ss.str();
            const auto q = a.find("noNamespaceSchemaLocation=\"") + 27;
            ++files;
            if (DocTools::toXml(c, a.substr(q, a.find('"', q) - q)) == a) ++identical;
            else mismatched.push_back(name);
            t.addDoc(c);
        }
    }
    std::printf("  Godot corpus: %zu/%zu byte-identical\n", identical, files);
    for (const auto& n : mismatched) std::printf("    differs: %s\n", n.c_str());
    CHECK(files > 0 && identical + 1 >= files, "Godot XML re-serialises byte-identically");
    DocMarkdown md(t);
    for (const auto& [n, c] : t.classes) md.classPage(c);
    std::printf("  Godot corpus: %zu classes rendered, %zu link errors\n", t.classes.size(), md.errors().size());
    for (std::size_t i = 0; i < md.errors().size() && i < 5; ++i) std::printf("    %s\n", md.errors()[i].c_str());
}

// --- generators -------------------------------------------------------------
class GenBase : public Object {};

static void testClassDBGenerator() {
    auto& db = ClassDB::getInstance();
    db.clear();
    db.registerClass("GenBase", "Object", [] { return new GenBase(); });
    db.registerProperty("GenBase", "speed", typeid(float), 1.5f);
    db.registerProperty("GenBase", "label", typeid(std::string), std::string("hi"));
    db.registerMethod("GenBase", "jump", [](Object&, std::vector<std::any>) { return std::any(); });
    db.registerClass("GenChild", "GenBase", [] { return new GenBase(); });
    db.registerProperty("GenChild", "speed", typeid(float), 3.0f);   // changed default -> overrides
    db.registerProperty("GenChild", "label", typeid(std::string), std::string("hi"));  // same -> inherited
    db.registerProperty("GenChild", "count", typeid(int), 4);
    db.registerMethod("GenChild", "jump", [](Object&, std::vector<std::any>) { return std::any(); });
    db.registerMethod("GenChild", "dash", [](Object&, std::vector<std::any>) { return std::any(); });
    db.registerAbstract("GenAbstract", "Object");

    DocTools docs;
    int n = docgen::addClassDB(docs, db);
    CHECK(n == static_cast<int>(db.classCount()), "one doc per ClassDB class");
    const auto* b = docs.getDoc("GenBase");
    CHECK(b && b->inherits == "Object" && b->apiType == "core", "class + base");
    CHECK(b && b->findProperty("speed") && b->findProperty("speed")->type == "float" &&
              b->findProperty("speed")->defaultValue == "1.5",
          "float property + default");
    CHECK(b && b->findProperty("label")->type == "String" && b->findProperty("label")->defaultValue == "\"hi\"",
          "string property");
    CHECK(b && b->findMethod("jump") && b->findMethod("jump")->qualifiers == "vararg", "method documented");
    const auto* c = docs.getDoc("GenChild");
    CHECK(c && c->findProperty("speed") && c->findProperty("speed")->overrides == "GenBase" &&
              c->findProperty("speed")->defaultValue == "3.0",
          "changed default becomes override");
    CHECK(c && !c->findProperty("label"), "unchanged inherited property omitted");
    CHECK(c && c->findProperty("count")->type == "int" && c->findProperty("count")->defaultValue == "4", "int prop");
    CHECK(c && !c->findMethod("jump") && c->findMethod("dash"), "inherited methods omitted");
    CHECK(docs.getDoc("GenAbstract") && docs.getDoc("GenAbstract")->keywords == "abstract", "abstract marked");
    CHECK(docs.inheriting["GenBase"].count("GenChild") == 1, "hierarchy indexed");
    db.clear();
}

static void testFlowGenerator() {
    auto names = flowNodeTypeNames();
    bool allCreate = !names.empty();
    for (const auto& n : names) allCreate = allCreate && createFlowNode(n) != nullptr;
    CHECK(allCreate, "every listed Flow node type is creatable");
    CHECK(std::is_sorted(names.begin(), names.end()), "type names sorted");
    CHECK(std::find(names.begin(), names.end(), "ForEach") != names.end(), "ForEach listed");
    registerFlowNodeType("DocTestNode", [] { return createFlowNode("Add"); });
    auto names2 = flowNodeTypeNames();
    CHECK(std::find(names2.begin(), names2.end(), "DocTestNode") != names2.end(), "registry types listed");

    DocTools docs;
    int n = docgen::addFlowNodes(
        docs, names, [](const std::string& t) { return createFlowNode(t); },
        [](const FlowPin& p) { return std::string(pinTypeName(p.type)); },
        [](const FlowPin& p) { return p.type == PinType::Exec ? std::string() : flowPinToString(p); });
    CHECK(n == static_cast<int>(names.size()), "one doc per node type");
    CHECK(docs.hasDoc("FlowNode") && docs.getDoc("FlowNode")->keywords == "abstract", "FlowNode base");
    CHECK(docs.inheriting["FlowNode"].size() == names.size(), "all inherit FlowNode");
    auto add = createFlowNode("Add");
    const auto* a = docs.getDoc("Add");
    CHECK(a && a->apiType == "flow", "flow api type");
    std::size_t dataIn = 0, dataOut = 0;
    for (const auto& p : add->inputs) dataIn += p.type != PinType::Exec && p.type != PinType::None;
    for (const auto& p : add->outputs) dataOut += p.type != PinType::Exec && p.type != PinType::None;
    std::size_t ins = 0, outs = 0;
    if (a)
        for (const auto& p : a->properties) {
            ins += p.setter == "input";
            outs += p.getter == "output";
        }
    CHECK(a && ins == dataIn && outs == dataOut, "Add pins -> members");
    const auto* fe = docs.getDoc("ForEach");
    CHECK(fe && !fe->signals.empty(), "exec outputs -> signals");
    bool namesOk = true;
    for (const auto& [cn, c] : docs.classes)
        for (const auto& p : c.properties)
            namesOk = namesOk && p.name.find(' ') == std::string::npos && p.name.find('.') == std::string::npos;
    CHECK(namesOk, "member names identifier-safe");
    CHECK(docgen::memberName("Delta Time!") == "delta_time" && docgen::memberName("") == "value", "memberName");

    // Script natives.
    ScriptInterpreter si;
    si.registerFunction("spawn_enemy", [](const std::vector<ScriptValue>&) { return ScriptValue(0.0f); });
    auto natives = si.nativeNames();
    CHECK(si.hasNative("sqrt") && si.hasNative("spawn_enemy"), "hasNative");
    CHECK(std::is_sorted(natives.begin(), natives.end()), "nativeNames sorted");
    docgen::addNatives(docs, natives);
    const auto* fs = docs.getDoc("@FMScript");
    CHECK(fs && fs->findMethod("clamp") && fs->findMethod("spawn_enemy") && fs->apiType == "script",
          "@FMScript natives");

    // Markdown over the whole generated set: types must all resolve.
    DocMarkdown md(docs);
    for (const auto& [cn, c] : docs.classes) md.classPage(c);
    CHECK(md.errors().empty(), "generated reference renders without errors");
    for (std::size_t i = 0; i < md.errors().size() && i < 5; ++i) std::printf("  %s\n", md.errors()[i].c_str());
}

static void testRegenerateOnDisk() {
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / "fm_doc_test_classes";
    fs::remove_all(dir);

    DocTools first = sampleTools();
    std::string err;
    CHECK(docgen::regenerate(first, dir.string(), &err) == 2, "first regenerate writes 2 classes");
    CHECK(fs::exists(dir / "Node3D.xml") && fs::exists(dir / "Object.xml"), "files written");

    // API changed: Object removed, Node3D gained a method; prose must survive.
    DocTools gen;
    DocData::ClassDoc c;
    c.name = "Node3D";
    c.methods = {method("translate", {{"offset", "Vec3"}}), method("hide")};
    gen.addDoc(c);
    CHECK(docgen::regenerate(gen, dir.string(), &err) == 1, "second regenerate");
    CHECK(!fs::exists(dir / "Object.xml"), "removed class erased");
    DocTools back;
    CHECK(back.loadClasses(dir.string(), &err) == 1, "loadClasses");
    const auto* n = back.getDoc("Node3D");
    CHECK(n && n->briefDescription == "A 3D object with a transform.", "class prose survives regenerate");
    CHECK(n && n->findMethod("translate") && n->findMethod("translate")->description == "Moves by [param offset].",
          "method prose survives regenerate");
    CHECK(n && n->findMethod("hide") && n->findMethod("rotate") == nullptr, "skeleton updated");

    // Malformed XML on disk: regenerate refuses and leaves files alone.
    { std::ofstream(dir / "Broken.xml") << "<class name=\"Broken\">"; }
    DocTools gen2 = gen;
    CHECK(docgen::regenerate(gen2, dir.string(), &err) == -1 && has(err, "Broken.xml"), "malformed XML aborts");
    CHECK(fs::exists(dir / "Node3D.xml"), "nothing erased on failure");
    CHECK(back.loadClasses((dir / "missing").string(), &err) == -1, "loadClasses missing dir");

    // Schema location relative to the output folder (Godot save_classes).
    DocTools sch = sampleTools();
    CHECK(sch.saveClasses((dir / "modules" / "zip" / "doc_classes").string(), (dir / "doc" / "class.xsd").string()),
          "saveClasses with schema file");
    {
        std::ifstream in(dir / "modules" / "zip" / "doc_classes" / "Node3D.xml");
        std::stringstream ss;
        ss << in.rdbuf();
        CHECK(has(ss.str(), "xsi:noNamespaceSchemaLocation=\"../../../doc/class.xsd\""), "relative schema path");
    }
    CHECK(has(DocTools::toXml(sampleNode(), "https://x/class.xsd"), "noNamespaceSchemaLocation=\"https://x/class.xsd\""),
          "explicit schema location");

    // Markdown output.
    fs::path mdDir = dir / "md";
    DocTools all = sampleTools();
    auto errs = docgen::renderMarkdown(all, mdDir.string());
    CHECK(errs.empty(), "renderMarkdown no errors");
    CHECK(fs::exists(mdDir / "Node3D.md") && fs::exists(mdDir / "index.md"), "markdown files");
    fs::remove_all(dir);
}

#define RUN(f) do { std::fprintf(stderr, "[%s]\n", #f); f(); } while (0)
int main() {
    RUN(testXmlEntities);
    RUN(testHelpers);
    RUN(testSorting);
    RUN(testXmlRoundTrip);
    RUN(testMultilineStable);
    RUN(testLoadErrors);
    RUN(testInheritanceIndex);
    RUN(testMerge);
    RUN(testStatus);
    RUN(testMarkdown);
    RUN(testTypeAndEnumLinks);
    RUN(testClassDBGenerator);
    RUN(testFlowGenerator);
    RUN(testRegenerateOnDisk);
    RUN(testGodotCorpus);
    std::printf("doc_data_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
