// ============================================================================
// FM Engine — shared/Json.h test
// ----------------------------------------------------------------------------
// \u escapes (incl. surrogate pairs), control-character escaping, invalid
// escapes rejected, NaN/Inf -> null, and number round-trips:
//   * integers within +-2^53 (ids, sizes, hashes) are written exactly,
//   * other doubles round-trip exactly,
//   * fractions that are exactly floats use the shortest text that reads
//     back as the same float (0.1f -> "0.1").
// ============================================================================
#include "shared/Json.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s (line %d)\n", std::string(m).c_str(), __LINE__); } } while (0)

using fm::JsonValue;

static std::string num(double d) { return fm::serializeJson(JsonValue::makeNumber(d)); }
static double back(const std::string& s) {
    JsonValue v;
    return fm::parseJson(s, v) ? v.asNumber() : std::numeric_limits<double>::quiet_NaN();
}

int main() {
    // ---- strings ----
    {
        JsonValue v;
        CHECK(fm::parseJson("{\"a\":\"x\\u00e9\\ud83d\\ude00\\u0001\"}", v), "parse \\u escapes");
        CHECK(v.find("a") && v.find("a")->asString() == "x\xc3\xa9\xf0\x9f\x98\x80\x01", "UTF-8 decode incl. surrogate pair");
        CHECK(fm::serializeJson(v) == "{\"a\":\"x\xc3\xa9\xf0\x9f\x98\x80\\u0001\"}", "control chars escaped, UTF-8 kept");
        JsonValue bad;
        CHECK(!fm::parseJson("\"\\ud800\"", bad), "lone high surrogate rejected");
        CHECK(!fm::parseJson("\"\\udc00\"", bad), "lone low surrogate rejected");
        CHECK(!fm::parseJson("\"\\uzz00\"", bad), "bad hex rejected");
        JsonValue s = JsonValue::makeString("tab\tnl\nq\"bs\\");
        JsonValue r;
        CHECK(fm::parseJson(fm::serializeJson(s), r) && r.asString() == s.asString(), "escape round trip");
    }
    // ---- special numbers ----
    CHECK(num(std::nan("")) == "null", "NaN -> null");
    CHECK(num(std::numeric_limits<double>::infinity()) == "null", "Inf -> null");
    CHECK(num(-std::numeric_limits<double>::infinity()) == "null", "-Inf -> null");
    // ---- fixed expectations ----
    CHECK(num(0.1f) == "0.1", "0.1f");
    CHECK(num(0.1) == "0.1", "0.1");
    CHECK(num(2.5) == "2.5", "2.5");
    CHECK(num(100) == "100", "100");
    CHECK(num(-7) == "-7", "-7");
    CHECK(num(-0.0) == "0", "-0 -> 0");
    CHECK(num(1.0 / 3) == "0.3333333333333333", "1/3");
    CHECK(num(1.5e-7) == "1.5e-07", "1.5e-7");
    CHECK(num(1.2e30) == "1.2e+30", "1.2e30");
    CHECK(num(1.2e10) == "12000000000", "1.2e10 is an integer");
    CHECK(num(1234567.25) == "1234567.2", "float-exact fraction uses float-shortest form");
    CHECK(float(back(num(1234567.25))) == 1234567.25f, "... and reads back as the same float");
    // Integers that are exactly floats used to be shortened and corrupted.
    for (double d : {123456784.0, 4294967296.0, 4294967040.0, 9007199254740992.0, 1e15, -2147483648.0, 16777216.0}) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.0f", d);
        CHECK(num(d) == buf, "integer exact: " + num(d) + " vs " + buf);
        CHECK(back(num(d)) == d, std::string("integer round trip ") + buf);
    }
    // ---- randomized round trips ----
    std::mt19937_64 rng(1234);
    std::uniform_real_distribution<double> mant(-1.0, 1.0);
    std::uniform_int_distribution<int> expo(-40, 40);
    int bad = 0;
    for (int i = 0; i < 20000; ++i) {
        double d = mant(rng) * std::pow(10.0, expo(rng));
        if (back(num(d)) != d) ++bad;                                   // doubles: exact
        float f = static_cast<float>(d);
        if (std::isfinite(f) && static_cast<float>(back(num(f))) != f) ++bad;  // floats: same float
        std::int64_t n = static_cast<std::int64_t>(rng() >> 11) * ((i & 1) ? -1 : 1);  // < 2^53
        if (back(num(static_cast<double>(n))) != static_cast<double>(n)) ++bad;     // ints: exact
    }
    CHECK(bad == 0, "60000 randomized round trips (" + std::to_string(bad) + " mismatches)");

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail ? 1 : 0;
}
