// FM Engine — non-throwing number parsing (Phase 1, finding A-01).
//
// Covers engine/core/NumberParse.h and the call sites that used std::stof / std::stod /
// std::stoll on user text: FM Script literals (Script.h) and fm::JSON numbers (core/JSON.h).
// Before the fix a 400-digit FM Script literal threw std::out_of_range, which aborts the
// exception-less Wasm build. Every case below must complete without an exception and report
// an exact error where the value cannot be represented.

#include "core/EngineLoop.h"
#include "core/JSON.h"
#include "core/NumberParse.h"
#include "editor/Editor.h"
#include "scripting/Script.h"

#include <clocale>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

namespace {
int gPass = 0, gFail = 0;
void check(bool ok, const char* what) {
    if (ok) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", what); }
}
#define CHECK(x) check((x), #x)

bool hasError(const fm::ScriptCompiler& c, const std::string& needle) {
    for (const auto& e : c.errors())
        if (e.message.find(needle) != std::string::npos) return true;
    return false;
}
}  // namespace

int main() {
    using fm::NumberParseResult;
    float f = -1.0f;
    double d = -1.0;
    long long i = -1;

    // --- parseFloat ---------------------------------------------------------------------------
    CHECK(fm::parseFloat("3.25", f) == NumberParseResult::Ok && f == 3.25f);
    CHECK(fm::parseFloat("-0.5", f) == NumberParseResult::Ok && f == -0.5f);
    CHECK(fm::parseFloat("+7", f) == NumberParseResult::Ok && f == 7.0f);
    CHECK(fm::parseFloat("5.", f) == NumberParseResult::Ok && f == 5.0f);
    CHECK(fm::parseFloat("0.1", f) == NumberParseResult::Ok && f == 0.1f);  // correctly rounded
    CHECK(fm::parseFloat("1e3", f) == NumberParseResult::Ok && f == 1000.0f);
    CHECK(fm::parseFloat("340282346638528859811704183484516925440", f) == NumberParseResult::Ok &&
          f == std::numeric_limits<float>::max());
    f = 9.0f;
    CHECK(fm::parseFloat(std::string(400, '4'), f) == NumberParseResult::OutOfRange && f == 9.0f);
    CHECK(fm::parseFloat("-" + std::string(60, '9'), f) == NumberParseResult::OutOfRange);
    CHECK(fm::parseFloat("1e39", f) == NumberParseResult::OutOfRange);
    CHECK(fm::parseFloat("0." + std::string(80, '0') + "1", f) == NumberParseResult::Ok && f == 0.0f);
    CHECK(fm::parseFloat("-1e-60", f) == NumberParseResult::Ok && f == 0.0f && std::signbit(f));
    CHECK(fm::parseFloat("", f) == NumberParseResult::Invalid);
    CHECK(fm::parseFloat("-", f) == NumberParseResult::Invalid);
    CHECK(fm::parseFloat(".", f) == NumberParseResult::Invalid);
    CHECK(fm::parseFloat("1.2.3", f) == NumberParseResult::Invalid);
    CHECK(fm::parseFloat("1e", f) == NumberParseResult::Invalid);
    CHECK(fm::parseFloat("inf", f) == NumberParseResult::Invalid);
    CHECK(fm::parseFloat("nan", f) == NumberParseResult::Invalid);
    CHECK(fm::parseFloat("12abc", f) == NumberParseResult::Invalid);
    CHECK(fm::parseFloat(" 1", f) == NumberParseResult::Invalid);

    // --- parseDouble / parseInt64 -------------------------------------------------------------
    CHECK(fm::parseDouble("1e308", d) == NumberParseResult::Ok && d == 1e308);
    CHECK(fm::parseDouble("1e999", d) == NumberParseResult::OutOfRange);
    CHECK(fm::parseDouble("-1e-999", d) == NumberParseResult::Ok && d == 0.0 && std::signbit(d));
    CHECK(fm::parseDouble("1e400000000000000000000", d) == NumberParseResult::OutOfRange);
    CHECK(fm::parseInt64("9223372036854775807", i) == NumberParseResult::Ok && i == 9223372036854775807LL);
    CHECK(fm::parseInt64("-9223372036854775808", i) == NumberParseResult::Ok);
    CHECK(fm::parseInt64("9223372036854775808", i) == NumberParseResult::OutOfRange);
    CHECK(fm::parseInt64("-", i) == NumberParseResult::Invalid);
    CHECK(fm::parseInt64("12x", i) == NumberParseResult::Invalid);

    // Locale independence: a ',' decimal separator must not change results (std::stof would).
    if (std::setlocale(LC_NUMERIC, "de_DE.UTF-8") || std::setlocale(LC_NUMERIC, "fr_FR.UTF-8")) {
        CHECK(fm::parseFloat("2.5", f) == NumberParseResult::Ok && f == 2.5f);
        std::setlocale(LC_NUMERIC, "C");
    }

    // --- FM Script ------------------------------------------------------------------------------
    const std::string huge(400, '4');
    const char* contexts[] = {
        "func update(dt)\n  set r %s\nend\n",
        "func update(dt)\n  print %s\nend\n",
        "func update(dt)\n  set position %s 0 0\nend\n",
        "func update(dt)\n  set position 0 -%s 0\nend\n",
        "func update(dt)\n  if x %s then\n    print 1\n  end\nend\n",
        "func update(dt)\n  if x -%s then\n    print 1\n  end\nend\n",
        "func update(dt)\n  repeat %s\n    print 1\n  end\nend\n",
        "func update(dt)\n  switch x\n    case %s:\n      print 1\n  end\nend\n",
        "func w()\n  set i i +%s==%s 1\nend\n",
    };
    for (const char* ctx : contexts) {
        std::string src = ctx;
        for (std::size_t p; (p = src.find("%s")) != std::string::npos;) src.replace(p, 2, huge);
        fm::ScriptCompiler c;
        bool threw = false;
        try { c.compile(src); } catch (...) { threw = true; }
        check(!threw, ("no exception: " + std::string(ctx)).c_str());
        check(hasError(c, "number literal out of range"), ("exact error: " + std::string(ctx)).c_str());
    }
    {   // In-range literals keep compiling exactly as before.
        fm::ScriptCompiler c;
        c.compile("func update(dt)\n  set position 10 -5 0.25\n  repeat 3\n    print 1.5\n  end\nend\n");
        CHECK(c.errors().empty());
    }
    {   // repeat with a float that fits but is outside int's range: exact error, no UB.
        fm::ScriptCompiler c;
        bool threw = false;
        try { c.compile("func update(dt)\n  repeat 99999999999\n    print 1\n  end\nend\n"); } catch (...) { threw = true; }
        CHECK(!threw);
        CHECK(hasError(c, "repeat count out of range"));
    }

    // --- fm::JSON -----------------------------------------------------------------------------
    {
        fm::JSONValue v;
        std::string err;
        bool threw = false;
        bool ok = false;
        try { ok = fm::JSONValue::parse("[1e999]", v, &err); } catch (...) { threw = true; }
        CHECK(!threw);
        CHECK(!ok && err.find("Number out of range") != std::string::npos);
        try { ok = fm::JSONValue::parse("[123456789012345678901234567890]", v, &err); } catch (...) { threw = true; }
        CHECK(!threw && ok && v.is_array() && std::fabs(v.as_array()[0].as_double() - 1.2345678901234568e29) < 1e15);
        CHECK(fm::JSONValue::parse("{\"a\":-12,\"b\":0.5,\"c\":1e-999}", v, &err));
        CHECK(v.find("a") && v.find("a")->as_double() == -12.0);
        CHECK(v.find("b") && v.find("b")->as_double() == 0.5);
        CHECK(v.find("c") && v.find("c")->as_double() == 0.0);
    }

    // --- CVarRegistry::importConfig (EngineLoop.h): was std::stod on project-file text ----------
    {
        auto& reg = fm::CVarRegistry::instance();
        reg.registerInt("np_test.int", 7);
        reg.registerFloat("np_test.float", 0.25);
        reg.registerBool("np_test.bool", false);
        const fm::CVar* iv = reg.get("np_test.int");
        const fm::CVar* fv = reg.get("np_test.float");
        CHECK(iv && fv);
        if (iv && fv) {
            // Malformed / out-of-range values are skipped (no exception, value unchanged).
            const std::map<std::string, std::string> bad = {
                {"np_test.int", "12abc"}, {"np_test.float", std::string(400, '9')}};
            CHECK(reg.importConfig(bad) == 0);
            CHECK(iv->getInt() == 7 && fv->getFloat() == 0.25);
            CHECK(reg.importConfig({{"np_test.int", "1e19"}}) == 0 && iv->getInt() == 7);  // beyond long long export
            CHECK(reg.importConfig({{"np_test.float", "nan"}}) == 0 && fv->getFloat() == 0.25);
            CHECK(reg.importConfig({{"np_test.float", "inf"}}) == 0 && fv->getFloat() == 0.25);
            CHECK(reg.importConfig({{"np_test.int", ""}, {"np_test.float", "   "}}) == 0);
            // Well-formed values (with the whitespace config files carry) still import.
            CHECK(reg.importConfig({{"np_test.int", " 42 "}, {"np_test.float", "1.5e2\n"}, {"np_test.bool", "true"}}) == 3);
            CHECK(iv->getInt() == 42 && fv->getFloat() == 150.0);
            // Round trip through exportConfig.
            const auto exported = reg.exportConfig();
            CHECK(reg.importConfig(exported) >= 3 && iv->getInt() == 42);
        }
    }

    // --- EditorState::deserialize (Editor.h): was std::stod / std::stoi ------------------------
    {
        fm::EditorState st;
        auto good = st.serialize();
        good["timeScale"] = "0.5";
        good["selectedEntityIndex"] = "3";
        CHECK(st.deserialize(good) && st.timeScale() == 0.5 && st.selectedEntityIndex() == 3);
        const char* badScales[] = {"fast", "1e999", "nan", "", "0.5x"};
        for (const char* b : badScales) {
            auto m = good; m["timeScale"] = b;
            fm::EditorState s2;
            CHECK(!s2.deserialize(m) && s2.timeScale() == 1.0);  // rejected, state untouched
        }
        const char* badIdx[] = {"x", "2147483648", "-2147483649", "99999999999999999999", "1.5", ""};
        for (const char* b : badIdx) {
            auto m = good; m["selectedEntityIndex"] = b;
            fm::EditorState s2;
            CHECK(!s2.deserialize(m) && s2.selectedEntityIndex() == -1);
        }
        auto edge = good; edge["selectedEntityIndex"] = "-2147483648";
        fm::EditorState s3;
        CHECK(s3.deserialize(edge) && s3.selectedEntityIndex() == -2147483647 - 1);
    }

    std::printf("Passed: %d, Failed: %d\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
