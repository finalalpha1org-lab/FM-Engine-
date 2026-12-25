// FM Engine test: Godot core ports batch 3 — Array, StringBuilder,
// StringBuffer, IPAddress, Logger.
#include <core/Array.h>
#include <core/StringBuilder.h>
#include <core/StringBuffer.h>
#include <core/IPAddress.h>
#include <core/LoggerSinks.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include <cstdio>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testArray() {
    fm::Array a;
    CHECK(a.is_empty(), "empty initially");
    CHECK(a.size() == 0, "size 0");

    a.push_back(fm::JSONValue(1));
    a.push_back(fm::JSONValue("two"));
    a.push_back(fm::JSONValue(3.0));
    CHECK(a.size() == 3, "size 3 after push_back");
    CHECK(a[0].as_int() == 1, "element [0] = 1");
    CHECK(a[1].as_string() == "two", "element [1] = two");
    CHECK(a.front().as_int() == 1, "front = 1");
    CHECK(a.back().as_double() == 3.0, "back = 3.0");

    a.append(fm::JSONValue(4));
    CHECK(a.size() == 4, "append works");

    a.insert(1, fm::JSONValue("inserted"));
    CHECK(a.size() == 5, "insert size 5");
    CHECK(a[1].as_string() == "inserted", "inserted at index 1");

    fm::JSONValue popped = a.pop_back();
    CHECK(popped.as_int() == 4, "pop_back returns 4");
    CHECK(a.size() == 4, "size 4 after pop_back");

    fm::JSONValue poppedFront = a.pop_front();
    CHECK(poppedFront.as_int() == 1, "pop_front returns 1");
    CHECK(a.size() == 3, "size 3 after pop_front");

    a.erase(0);
    CHECK(a.size() == 2, "size 2 after erase");

    fm::Array sliced = a.slice(0, 1);
    CHECK(sliced.size() == 1, "slice size 1");
    CHECK(sliced[0].as_string() == "two", "slice content");

    fm::Array dup = a.duplicate();
    CHECK(dup.size() == a.size(), "duplicate same size");
    bool dupEq = (dup.size() == a.size());
    for (int i = 0; i < a.size() && dupEq; ++i) {
        dupEq = (dup[i].dump() == a[i].dump());
    }
    CHECK(dupEq, "duplicate equals original");

    // sort
    fm::Array nums = {fm::JSONValue(3), fm::JSONValue(1), fm::JSONValue(2)};
    nums.sort();
    CHECK(nums[0].as_int() == 1, "sorted first = 1");
    CHECK(nums[2].as_int() == 3, "sorted last = 3");

    // reduce
    fm::Array rd = {fm::JSONValue(1), fm::JSONValue(2), fm::JSONValue(3)};
    fm::JSONValue result = rd.reduce(fm::JSONValue(0),
        [](const fm::JSONValue& acc, const fm::JSONValue& v) {
            return fm::JSONValue(acc.as_int() + v.as_int());
        });
    CHECK(result.as_int() == 6, "reduce sum = 6");

    // min / max
    CHECK(rd.min().as_int() == 1, "min = 1");
    CHECK(rd.max().as_int() == 3, "max = 3");

    // iteration
    int count = 0;
    for (const auto& v : rd) { (void)v; ++count; }
    CHECK(count == 3, "iteration count = 3");

    // clear
    a.clear();
    CHECK(a.is_empty(), "clear works");
}

static void testStringBuilder() {
    fm::StringBuilder sb;
    CHECK(sb.numStringsAppended() == 0, "no strings appended initially");

    sb.append("Hello, ");
    sb.append("world!");
    CHECK(sb.numStringsAppended() == 2, "2 strings appended");
    CHECK(sb.asString() == "Hello, world!", "concatenated string");
    CHECK(sb.getStringLength() == 13, "string length = 13");

    sb += " More text.";
    CHECK(sb.asString() == "Hello, world! More text.", "operator+= works");

    fm::StringBuilder sb2;
    std::string s = sb2 + std::string("chain") + "ed";
    CHECK(s == "chained", "operator+ chaining works");

    CHECK(sb.as_string() == sb.asString(), "as_string alias works");
}

static void testStringBuffer() {
    fm::StringBuffer<16> sb;
    CHECK(sb.length() == 0, "empty initially");

    sb.append(static_cast<char32_t>('A'));
    sb.append(static_cast<char32_t>('B'));
    sb.append(static_cast<char32_t>('C'));
    CHECK(sb.length() == 3, "length 3 after appends");
    CHECK(sb.asString() == "ABC", "content ABC");

    sb.append("def");
    CHECK(sb.length() == 6, "length 6 after string append");
    CHECK(sb.asString() == "ABCdef", "content ABCdef");

    fm::StringBuffer<4> small;
    small.append("hello");
    CHECK(small.asString() == "hello", "short buffer overflow handled");
    CHECK(small.length() == 5, "length 5 for overflow");

    fm::StringBuffer<64> num;
    num.append("42");
    CHECK(num.asInt() == 42, "asInt = 42");

    fm::StringBuffer<64> dbl;
    dbl.append("3.14");
    CHECK(dbl.asDouble() == 3.14, "asDouble = 3.14");

    sb += static_cast<char32_t>('!');
    CHECK(sb.asString() == "ABCdef!", "operator+= char");
}

static void testIPAddress() {
    fm::IPAddress ip1("192.168.1.1");
    CHECK(ip1.isValid(), "IPv4 address is valid");
    CHECK(ip1.isIPv4(), "is IPv4");
    CHECK(ip1.toString() == "192.168.1.1", "toString = 192.168.1.1");
    CHECK(!ip1.isWildcard(), "not wildcard");

    fm::IPAddress ip2("0.0.0.0");
    CHECK(ip2.isValid(), "0.0.0.0 is valid");
    // Godot semantics: only "*" is the wildcard; 0.0.0.0 is a valid address.
    CHECK(!ip2.isWildcard(), "0.0.0.0 is not the wildcard");
    CHECK(fm::IPAddress("*").isWildcard() && !fm::IPAddress("*").isValid(), "\"*\" is the wildcard");

    CHECK(ip1 == fm::IPAddress("192.168.1.1"), "equality");
    CHECK(ip1 != ip2, "inequality");

    CHECK(fm::IPAddress::isValidIPAddress("10.0.0.1"), "isValidIPAddress 10.0.0.1");
    CHECK(!fm::IPAddress::isValidIPAddress("not.an.ip"), "invalid IP rejected");
    CHECK(!fm::IPAddress::isValidIPAddress(""), "empty string invalid");

    fm::IPAddress ip3("256.1.1.1");
    CHECK(!ip3.isValid(), "256.1.1.1 is invalid");

    // IPv4 byte access
    const std::uint8_t* bytes = ip1.getIPv4();
    CHECK(bytes[0] == 192, "byte[0] = 192");
    CHECK(bytes[1] == 168, "byte[1] = 168");
    CHECK(bytes[2] == 1, "byte[2] = 1");
    CHECK(bytes[3] == 1, "byte[3] = 1");

    // setIPv4
    std::uint8_t newBytes[4] = {10, 20, 30, 40};
    ip1.setIPv4(newBytes);
    CHECK(ip1.toString() == "10.20.30.40", "setIPv4 works");

    // Clear
    ip1.clear();
    CHECK(!ip1.isValid(), "clear makes invalid");
}

static void testLogger() {
    fm::StdLogger stdLogger;
    stdLogger.logf("Test log message: %d\n", 42);
    stdLogger.logfError("Test error message: %s\n", "something");

    CHECK(std::string(fm::LogSink::errorTypeString(fm::LogSink::ERR_ERROR)) == "ERROR",
          "error type string");
    CHECK(std::string(fm::LogSink::errorTypeString(fm::LogSink::ERR_WARNING)) == "WARNING",
          "warning type string");
    CHECK(std::string(fm::LogSink::errorTypeString(fm::LogSink::ERR_SCRIPT)) == "SCRIPT ERROR",
          "script type string");
    CHECK(std::string(fm::LogSink::errorTypeString(fm::LogSink::ERR_SHADER)) == "SHADER ERROR",
          "shader type string");

    CHECK(std::string(fm::LogSink::errorTypeIndent(fm::LogSink::ERR_ERROR)) == "   ",
          "error indent");

    // Composite logger
    std::vector<fm::LogSink*> loggers = {&stdLogger};
    fm::CompositeLogger composite(loggers);
    composite.logf("Composite: %d\n", 7);
    composite.addLogger(&stdLogger);
    composite.logfError("Composite error: %d\n", 99);

    // Rotated file logger
    fm::RotatedFileLogger fileLogger("/tmp/fm_engine_test_log.txt", 5);
    fileLogger.logf("File log: %d\n", 123);
    fileLogger.logfError("File error: %s\n", "test");
    CHECK(true, "file logger ran without crash");
}

int main() {
    testArray();
    testStringBuilder();
    testStringBuffer();
    testIPAddress();
    testLogger();

    std::printf("\nGodot core batch 3 test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
