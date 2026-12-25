// FM Engine test: Godot core ports batch 5 — PropertyInfo, Marshalls,
// XMLParser.
#include <core/PropertyInfo.h>
#include <core/Marshalls.h>
#include <core/XMLParser.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testPropertyInfo() {
    fm::PropertyInfo pi(fm::PROPERTY_TYPE_INT, "health",
                        fm::PROPERTY_HINT_RANGE, "0,100",
                        fm::PROPERTY_USAGE_DEFAULT, "Node");

    CHECK(pi.type == fm::PROPERTY_TYPE_INT, "type is int");
    CHECK(pi.name == "health", "name is health");
    CHECK(pi.className == "Node", "class is Node");
    CHECK(pi.hint == fm::PROPERTY_HINT_RANGE, "hint is range");
    CHECK(pi.hintString == "0,100", "hint string 0,100");
    CHECK(pi.usage == fm::PROPERTY_USAGE_DEFAULT, "usage is default");

    // addedUsage
    fm::PropertyInfo pi2 = pi.addedUsage(fm::PROPERTY_USAGE_READ_ONLY);
    CHECK(pi2.usage == (fm::PROPERTY_USAGE_DEFAULT | fm::PROPERTY_USAGE_READ_ONLY),
          "addedUsage works");
    CHECK(pi.usage == fm::PROPERTY_USAGE_DEFAULT, "original unchanged");

    // toDict / fromDict round-trip
    fm::Dictionary d = pi.toDict();
    fm::PropertyInfo pi3 = fm::PropertyInfo::fromDict(d);
    CHECK(pi3.type == fm::PROPERTY_TYPE_INT, "round-trip type");
    CHECK(pi3.name == "health", "round-trip name");
    CHECK(pi3.className == "Node", "round-trip class");
    CHECK(pi3.hint == fm::PROPERTY_HINT_RANGE, "round-trip hint");
    CHECK(pi3.hintString == "0,100", "round-trip hint string");
    CHECK(pi3.usage == fm::PROPERTY_USAGE_DEFAULT, "round-trip usage");

    // Equality
    CHECK(pi == pi3, "equality works");
    fm::PropertyInfo pi4(fm::PROPERTY_TYPE_STRING, "name");
    CHECK(pi != pi4, "inequality works");

    // Default
    fm::PropertyInfo def;
    CHECK(def.type == fm::PROPERTY_TYPE_NIL, "default type NIL");

    // C-string constructor
    fm::PropertyInfo pi5(fm::PROPERTY_TYPE_BOOL, "enabled");
    CHECK(pi5.name == "enabled", "C-string name");
}

static void testMarshalls() {
    // encode/decode uint16
    std::uint8_t buf16[2];
    fm::encodeUint16(0x1234, buf16);
    CHECK(fm::decodeUint16(buf16) == 0x1234, "uint16 round-trip");

    // encode/decode uint32
    std::uint8_t buf32[4];
    fm::encodeUint32(0xDEADBEEF, buf32);
    CHECK(fm::decodeUint32(buf32) == 0xDEADBEEF, "uint32 round-trip");

    // encode/decode uint64
    std::uint8_t buf64[8];
    fm::encodeUint64(0x0123456789ABCDEFULL, buf64);
    CHECK(fm::decodeUint64(buf64) == 0x0123456789ABCDEFULL, "uint64 round-trip");

    // encode/decode float
    std::uint8_t bufF[4];
    fm::encodeFloat(3.14f, bufF);
    CHECK(std::fabs(fm::decodeFloat(bufF) - 3.14f) < 0.001f, "float round-trip");

    // encode/decode double
    std::uint8_t bufD[8];
    fm::encodeDouble(2.71828, bufD);
    CHECK(std::fabs(fm::decodeDouble(bufD) - 2.71828) < 0.0001, "double round-trip");

    // encode/decode C-string
    std::uint8_t bufS[64];
    int len = fm::encodeCString("hello", bufS);
    CHECK(len == 6, "cstring encode length 6");
    CHECK(std::strcmp(reinterpret_cast<char*>(bufS), "hello") == 0, "cstring decode");

    // vector3 to float32 array
    fm::Vec3 vecs[3] = {fm::Vec3(1,2,3), fm::Vec3(4,5,6), fm::Vec3(7,8,9)};
    auto floats = fm::vector3ToFloat32Array(vecs, 3);
    CHECK(floats.size() == 9, "9 floats for 3 vectors");
    CHECK(floats[0] == 1.0f && floats[1] == 2.0f && floats[2] == 3.0f, "first vector");
    CHECK(floats[3] == 4.0f && floats[4] == 5.0f && floats[5] == 6.0f, "second vector");
    CHECK(floats[6] == 7.0f && floats[7] == 8.0f && floats[8] == 9.0f, "third vector");

    // Little-endian verification
    std::uint8_t le[4];
    fm::encodeUint32(0x01020304, le);
    CHECK(le[0] == 0x04 && le[1] == 0x03 && le[2] == 0x02 && le[3] == 0x01,
          "little-endian byte order");
}

static void testXMLParser() {
    const std::string xml =
        "<?xml version=\"1.0\"?>\n"
        "<root attr1=\"value1\" attr2='value2'>\n"
        "  <!-- This is a comment -->\n"
        "  <child id=\"42\">Text content</child>\n"
        "  <empty/>\n"
        "  <data><![CDATA[<raw>text</raw>]]></data>\n"
        "</root>\n";

    fm::XMLParser parser;
    CHECK(parser.openBuffer(std::vector<std::uint8_t>(
        xml.begin(), xml.end())) == fm::XMLParser::OK, "open buffer OK");

    // Skip XML declaration.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_UNKNOWN, "xml decl skipped");

    // Root element.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_ELEMENT, "root element");
    CHECK(parser.getNodeName() == "root", "root name");
    CHECK(parser.getAttributeCount() == 2, "2 attributes on root");
    CHECK(parser.getAttributeName(0) == "attr1", "attr1 name");
    CHECK(parser.getAttributeValue(0) == "value1", "attr1 value");
    CHECK(parser.getAttributeName(1) == "attr2", "attr2 name");
    CHECK(parser.getAttributeValue(1) == "value2", "attr2 value");
    CHECK(parser.hasAttribute("attr1"), "hasAttribute attr1");
    CHECK(parser.hasAttribute("attr2"), "hasAttribute attr2");
    CHECK(!parser.hasAttribute("missing"), "no missing attr");
    CHECK(parser.getNamedAttributeValue("attr1") == "value1", "named attr1");
    CHECK(parser.getNamedAttributeValueSafe("attr2") == "value2", "safe named attr2");
    CHECK(parser.getNamedAttributeValue("nonexistent") == "", "missing attr returns empty");

    // Comment.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_COMMENT, "comment node");
    CHECK(parser.getNodeData() == " This is a comment ", "comment data");

    // Child element.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_ELEMENT, "child element");
    CHECK(parser.getNodeName() == "child", "child name");
    CHECK(parser.getAttributeCount() == 1, "1 attribute on child");
    CHECK(parser.getNamedAttributeValue("id") == "42", "child id=42");

    // Text.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_TEXT, "text node");
    CHECK(parser.getNodeData() == "Text content", "text content");

    // Child end.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_ELEMENT_END, "child end");
    CHECK(parser.getNodeName() == "child", "end name child");

    // Empty element.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_ELEMENT, "empty element");
    CHECK(parser.getNodeName() == "empty", "empty name");
    CHECK(parser.isEmpty(), "empty is empty");

    // CDATA.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_ELEMENT, "data element");
    CHECK(parser.getNodeName() == "data", "data name");
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_CDATA, "cdata node");
    CHECK(parser.getNodeData() == "<raw>text</raw>", "cdata content");

    // data end.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_ELEMENT_END, "data end");

    // Root end.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_ELEMENT_END, "root end");
    CHECK(parser.getNodeName() == "root", "end name root");

    // End of document.
    parser.read();
    CHECK(parser.getNodeType() == fm::XMLParser::NODE_NONE, "end of document");

    parser.close();
}

int main() {
    testPropertyInfo();
    testMarshalls();
    testXMLParser();

    std::printf("\nGodot core batch 5 test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
