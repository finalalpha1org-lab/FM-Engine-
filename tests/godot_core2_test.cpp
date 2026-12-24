// FM Engine test: Godot core ports batch 2 — StringName, Dictionary,
// OS, Memory, Time, Regex, PackedArrays.
#include <core/StringName.h>
#include <core/Dictionary.h>
#include <core/OS.h>
#include <core/Memory.h>
#include <core/Time.h>
#include <core/Regex.h>
#include <core/PackedArrays.h>

#include <cstdio>
#include <cstring>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testStringName() {
    fm::StringName a("hello");
    fm::StringName b("hello");
    fm::StringName c("world");

    CHECK(a == b, "interned strings are equal");
    CHECK(a != c, "different strings are not equal");
    CHECK(a == "hello", "compare with C string");
    CHECK(a == std::string("hello"), "compare with std::string");
    CHECK(a.string() == "hello", "string() returns content");
    CHECK(a.length() == 5, "length is 5");
    CHECK(!a.is_empty(), "not empty");
    CHECK(a.hash() == b.hash(), "same content has same hash");

    fm::StringName empty;
    CHECK(empty.is_empty(), "default StringName is empty");

    static const fm::StringName sn = FM_SNAME("cached_name");
    CHECK(sn == "cached_name", "SNAME macro works");
}

static void testDictionary() {
    fm::Dictionary d;
    CHECK(d.is_empty(), "empty initially");
    CHECK(d.size() == 0, "size 0");

    d.set("name", fm::JSONValue("FM"));
    d.set("version", fm::JSONValue(1));
    CHECK(d.size() == 2, "size 2 after set");
    CHECK(d.has("name"), "has name");
    CHECK(!d.has("missing"), "no missing key");
    CHECK(d.get("name").as_string() == "FM", "get string value");
    CHECK(d.get("version").as_int() == 1, "get int value");

    CHECK(d.get("missing").is_null(), "get missing returns null");
    CHECK(d.get("missing", fm::JSONValue("def")).as_string() == "def",
          "get with default");

    std::vector<std::string> keys = d.getKeyList();
    CHECK(keys.size() == 2, "2 keys in order");
    CHECK(keys[0] == "name", "first key is name");
    CHECK(keys[1] == "version", "second key is version");

    CHECK(d.erase("name"), "erase name");
    CHECK(!d.has("name"), "name erased");
    CHECK(d.size() == 1, "size 1 after erase");

    fm::Dictionary d2;
    d2.set("version", fm::JSONValue(2));
    d2.set("extra", fm::JSONValue("data"));
    d.merge(d2, false);
    CHECK(d.get("version").as_int() == 1, "merge no-overwrite keeps old");
    CHECK(d.has("extra"), "merge adds new key");
    d.merge(d2, true);
    CHECK(d.get("version").as_int() == 2, "merge overwrite updates");

    d.sort();
    keys = d.getKeyList();
    CHECK(keys[0] == "extra", "sorted: extra first");
    CHECK(keys[1] == "version", "sorted: version second");

    fm::Dictionary d3 = d.duplicate();
    CHECK(d3.size() == d.size(), "duplicate same size");
}

static void testOS() {
    fm::OS* os = fm::OS::getSingleton();
    CHECK(os != nullptr, "OS singleton exists");

    std::uint64_t t1 = os->getTicksUsec();
    CHECK(t1 > 0, "ticks_usec > 0");
    CHECK(os->getTicksMsec() > 0, "ticks_msec > 0");

    auto dt = os->getDateTime();
    CHECK(dt.year >= 2020, "year is recent");
    std::string dtStr = os->getDateTimeString();
    CHECK(dtStr.length() >= 19, "datetime string has length");

    std::int64_t now = os->getUnixTime();
    CHECK(now > 1700000000, "unix time is reasonable");

    std::string dt2 = os->getDateTimeStringFromUnixTime(now);
    std::int64_t back = os->getUnixTimeFromDateTimeString(dt2);
    CHECK(std::abs(back - now) < 2, "datetime round-trip close");

    CHECK(!os->getLocale().empty(), "locale not empty");
    CHECK(!os->getLocaleLanguage().empty(), "locale language not empty");
    CHECK(os->getProcessorCount() >= 1, "processor count >= 1");
    CHECK(!os->getProcessorName().empty(), "processor name not empty");
    CHECK(!os->getArchitectureName().empty(), "arch name not empty");
    CHECK(!os->getEnv("PATH", "default").empty(), "env PATH or default");
}

static void testMemory() {
    void* ptr = fm::Memory::alloc(128);
    CHECK(ptr != nullptr, "alloc 128 bytes");
    CHECK(fm::Memory::getTotalAlloc() >= 128, "total alloc tracks");

    void* zero = fm::Memory::allocZeroed(64);
    CHECK(zero != nullptr, "allocZeroed 64 bytes");
    CHECK(std::memcmp(zero, "\0", 1) == 0, "zeroed memory is zero");

    void* bigger = fm::Memory::realloc(ptr, 256);
    CHECK(bigger != nullptr, "realloc to 256");

    fm::Memory::free(bigger);
    fm::Memory::free(zero);

    void* sptr = fm::Memory::allocStatic(32);
    CHECK(sptr != nullptr, "allocStatic 32 bytes");
    CHECK(fm::Memory::getStaticAlloc() >= 32, "static alloc tracks");
    fm::Memory::freeStatic(sptr);

    void* aptr = fm::Memory::allocAlignedStatic(64, 16);
    CHECK(aptr != nullptr, "allocAlignedStatic 64 bytes, 16-align");
    CHECK(reinterpret_cast<std::uintptr_t>(aptr) % 16 == 0, "aligned pointer");
    fm::Memory::freeAlignedStatic(aptr);

    CHECK(!fm::Memory::isMemoryEmpty(), "memory not empty while tracked");
}

static void testTime() {
    fm::Time t;

    auto dt = t.getDateTimeDictFromUnixTime(1700000000);
    CHECK(dt.year == 2023, "unix 1700000000 -> 2023");

    std::string str = t.getDateTimeStringFromUnixTime(1700000000);
    CHECK(str.length() >= 19, "datetime string from unix");

    std::int64_t unix = t.getUnixTimeFromDateTimeString(str);
    CHECK(std::abs(unix - 1700000000) < 2, "round-trip close");

    auto sdt = t.getDateTimeDictFromSystem();
    CHECK(sdt.year >= 2020, "system datetime recent");
    std::string sstr = t.getDateTimeStringFromSystem();
    CHECK(sstr.length() >= 19, "system datetime string");
    CHECK(t.getUnixTimeFromSystem() > 1700000000.0, "system unix time");

    std::string timeStr = t.getTimeStringFromUnixTime(1700000000);
    CHECK(timeStr.length() == 8, "time string HH:MM:SS");
}

static void testRegex() {
    fm::Regex re;
    CHECK(re.compile("hello"), "compile simple pattern");
    CHECK(re.isValid(), "regex valid after compile");

    auto m = re.search("say hello world");
    CHECK(m.isValid, "search finds match");
    CHECK(m.match == "hello", "match is hello");

    auto m2 = re.search("goodbye world");
    CHECK(!m2.isValid, "search no match");

    fm::Regex numRe;
    numRe.compile("[0-9]+");
    auto all = numRe.searchAll("a1b22c333");
    CHECK(all.size() == 3, "searchAll finds 3 numbers");
    CHECK(all[0].match == "1", "first match is 1");
    CHECK(all[2].match == "333", "third match is 333");

    fm::Regex capRe;
    capRe.compile("(\\w+)@(\\w+)");
    auto cm = capRe.search("user@host");
    CHECK(cm.isValid, "capture match found");
    CHECK(cm.captures.size() == 2, "2 capture groups");
    CHECK(cm.captures[0] == "user", "capture 1 is user");
    CHECK(cm.captures[1] == "host", "capture 2 is host");

    fm::Regex subRe;
    subRe.compile("world");
    std::string replaced = subRe.sub("hello world", "FM");
    CHECK(replaced == "hello FM", "sub replaces first");
    replaced = subRe.sub("world world world", "FM", true);
    CHECK(replaced == "FM FM FM", "sub replaces all");

    fm::Regex badRe;
    CHECK(!badRe.compile("[invalid"), "invalid pattern fails");
    CHECK(!badRe.isValid(), "invalid regex is not valid");
}

static void testPackedArrays() {
    fm::PackedByteArray pba = {0xDE, 0xAD, 0xBE, 0xEF};
    CHECK(pba.size() == 4, "byte array size 4");
    CHECK(pba[0] == 0xDE, "byte array [0] = 0xDE");
    CHECK(pba.toHex() == "deadbeef", "byte array hex encoding");

    pba.append(0x01);
    CHECK(pba.size() == 5, "byte array append");
    auto sliced = pba.slice(1, 3);
    CHECK(sliced.size() == 2, "byte array slice");
    CHECK(sliced[0] == 0xAD, "slice content");

    fm::PackedInt32Array pia = {10, 20, 30};
    CHECK(pia.size() == 3, "int array size 3");
    CHECK(pia[1] == 20, "int array [1] = 20");
    pia.append(40);
    CHECK(pia.size() == 4, "int array append");
    pia.sort();
    CHECK(pia[0] == 10, "sorted first = 10");
    CHECK(pia[3] == 40, "sorted last = 40");

    fm::PackedStringArray psa = {"apple", "banana", "cherry"};
    CHECK(psa.size() == 3, "string array size 3");
    CHECK(psa[0] == "apple", "string array [0]");
    CHECK(psa.contains("banana"), "contains banana");
    CHECK(psa.find("cherry") == 2, "find cherry at index 2");
    CHECK(psa.find("missing") == -1, "find missing returns -1");
    psa.append("date");
    CHECK(psa.size() == 4, "string array append");
    psa.sort();
    CHECK(psa[0] == "apple", "sorted first = apple");
}

int main() {
    testStringName();
    testDictionary();
    testOS();
    testMemory();
    testTime();
    testRegex();
    testPackedArrays();

    std::printf("\nGodot core batch 2 test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
