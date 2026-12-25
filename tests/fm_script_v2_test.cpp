// FM Engine test: FM Script v2 — parser fixes (GDScript precedence, unary,
// grouping, lexing), semantic checker (GDScriptAnalyzer-style), code
// generator fixes (generated C++ is compiled with g++), and the new runtime
// interpreter (ScriptInterpreter.h).
#include <scripting/ScriptInterpreter.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// Run a script in the interpreter and return a global.
static fm::ScriptValue runGet(const std::string& src, const std::string& var,
                              bool* ok = nullptr) {
    fm::ScriptInterpreter in;
    in.setCaptureOutput(true);
    bool good = in.load(src) && in.run();
    if (ok) *ok = good;
    if (!good && !in.errors().empty())
        std::printf("  (script error line %zu: %s)\n", in.errors()[0].line,
                    in.errors()[0].message.c_str());
    return in.getGlobal(var);
}

static bool hasError(const fm::ScriptCompiler& c, const std::string& needle) {
    for (const auto& e : c.errors())
        if (e.message.find(needle) != std::string::npos) return true;
    return false;
}
static bool hasWarning(const fm::ScriptCompiler& c, const std::string& needle) {
    for (const auto& e : c.warnings())
        if (e.message.find(needle) != std::string::npos) return true;
    return false;
}

static void testPrecedence() {
    CHECK(near(runGet("set y 2 + 3 * 4\n", "y").asNumber(), 14), "prec: * binds tighter than +");
    // Was parsed as 1 + (1 > 1) = 1 before the fix; now (1 + 1) > 1 = true.
    CHECK(runGet("set c 1 + 1 > 1\n", "c").truthy(), "prec: + binds tighter than >");
    CHECK(!runGet("set c 1 + 1 > 5\n", "c").truthy(), "prec: (1+1) > 5 is false");
    CHECK(near(runGet("set y (2 + 3) * 4\n", "y").asNumber(), 20), "prec: parentheses");
    CHECK(near(runGet("set y 10 - 4 - 3\n", "y").asNumber(), 3), "prec: - is left-associative");
    CHECK(near(runGet("set y 2 * (3 + (4 - 1))\n", "y").asNumber(), 12), "prec: nested parentheses");
    CHECK(near(runGet("set y 17 % 5\n", "y").asNumber(), 2), "prec: modulo");
    CHECK(runGet("set a 1\nset b 0\nset c a > 0 and b == 0\n", "c").truthy(), "prec: and keyword");
    CHECK(runGet("set c 0 > 1 or 2 > 1\n", "c").truthy(), "prec: or keyword");
    CHECK(runGet("set c not 0 > 1\n", "c").truthy(), "prec: not binds looser than comparison");
    CHECK(runGet("set c !false\n", "c").truthy(), "prec: ! operator");
    CHECK(runGet("set c true && !false\n", "c").truthy(), "prec: bool literals");
}

static void testLexing() {
    // x-1 used to lex as `x` `-1` (two operands) and fail to parse.
    CHECK(near(runGet("set x 5\nset y x-1\n", "y").asNumber(), 4), "lex: x-1 is subtraction");
    CHECK(near(runGet("set x 5\nset y x - 1\n", "y").asNumber(), 4), "lex: x - 1 is subtraction");
    CHECK(near(runGet("set x 5\nset y -x\n", "y").asNumber(), -5), "lex: unary minus on variable");
    CHECK(near(runGet("set y fm_abs(-5)\n", "y").asNumber(), 5), "lex: negative literal in call");
    CHECK(near(runGet("set y = 7\n", "y").asNumber(), 7), "lex: optional '=' in set");

    fm::ScriptCompiler c;
    CHECK(c.compile("create node \"p\"\nset position 10 -5 0\n"), "lex: number list with negative");
    const auto& st = *c.ast().statements[1];
    CHECK(st.numbers.size() == 3 && near(st.numbers[1], -5), "lex: position y = -5");

    // Legacy `if x -5 then` still means x > -5.
    CHECK(c.compile("set x 0\nif x -5 then\nset r 1\nend\n"), "lex: legacy negative condition compiles");
    CHECK(c.ast().statements[1]->conditionVar == "x" &&
          near(c.ast().statements[1]->conditionValue, -5), "lex: legacy negative condition parsed");

    // Escapes
    fm::ScriptInterpreter in;
    in.setCaptureOutput(true);
    CHECK(in.load("set s \"a\\\"b\\\\c\\nd\"\n") && in.run(), "lex: escapes load");
    CHECK(in.getGlobal("s").toString() == "a\"b\\c\nd", "lex: escape sequences decoded");

    CHECK(!c.compile("set s \"unterminated\n"), "lex: unterminated string is an error");
    CHECK(hasError(c, "unterminated string"), "lex: unterminated string message");
    CHECK(!c.compile("set x 5;\n"), "lex: unexpected character is an error");
    CHECK(hasError(c, "unexpected character ';'"), "lex: unexpected character message");
    CHECK(!c.compile("set x 1.2.3\n"), "lex: malformed number is an error");
}

static void testAnalyzer() {
    fm::ScriptCompiler c;
    CHECK(!c.compile("break\n"), "analyzer: break outside loop rejected");
    CHECK(hasError(c, "'break' can only be used inside a loop"), "analyzer: break message");
    CHECK(!c.compile("continue\n"), "analyzer: continue outside loop rejected");
    CHECK(c.compile("repeat 3\nbreak\nend\n"), "analyzer: break inside loop ok");
    CHECK(c.compile("set d 1\nswitch d\ncase 1:\nbreak\nend\n"), "analyzer: break inside switch ok");
    CHECK(!c.compile("func f(a)\nreturn a\nend\nfunc f(b)\nreturn b\nend\n"), "analyzer: duplicate function rejected");
    CHECK(hasError(c, "already defined"), "analyzer: duplicate message");
    CHECK(!c.compile("func f(a, b)\nreturn a + b\nend\nset x f(1)\n"), "analyzer: arity mismatch rejected");
    CHECK(hasError(c, "expects 2 argument(s), got 1"), "analyzer: arity message");
    CHECK(c.compile("func f()\nreturn 1\nset x 2\nend\n"), "analyzer: unreachable code is only a warning");
    CHECK(hasWarning(c, "unreachable code"), "analyzer: unreachable warning");
    CHECK(c.compile("set x 1 / 0\n"), "analyzer: constant /0 is only a warning");
    CHECK(hasWarning(c, "division by zero"), "analyzer: /0 warning");
    CHECK(c.compile("set x 5\nset y x * 2\n") && c.warnings().empty(), "analyzer: clean script has no warnings");
}

static void testCodegenCompiles() {
    // Exercises every generator bug fixed in this pass; the generated C++ is
    // syntax-checked by g++ (as script_test does for older features).
    const std::string src =
        "func double_it(v)\n"
        "  set tmp v * 2\n"            // function local (was undeclared)
        "  return tmp\n"
        "end\n"
        "create node \"my box\"\n"      // name with a space (was invalid C++)
        "set position 1 -2 3\n"
        "set rotation 0 90 0\n"         // setRotation takes a Quat
        "set name \"say \\\"hi\\\"\"\n" // escaped quotes in a literal
        "set greet \"a\" + \"b\"\n"     // literal + literal
        "print greet\n"                 // string var printed with %s
        "set n 7\n"
        "set m n % 3\n"
        "if n > 10 then\n  set big 1\nelif n > 5 then\n  set mid 1\nelse\n  set small 1\nend\n"
        "switch n\ncase 7:\n  set seven 1\ndefault:\n  set other 1\nend\n"
        "for i from 1 to 3\n  set total total + i\nend\n"
        "set k fm_abs(-3) + abs(-2)\n"
        "set d double_it(4)\n"
        "stop\n";
    fm::ScriptCompiler c;
    CHECK(c.compile(src), "codegen: v2 script compiles to C++");
    for (const auto& e : c.errors()) std::printf("  err line %zu: %s\n", e.line, e.message.c_str());
    const std::string& cpp = c.cppSource();
    CHECK(cpp.find("\\n    {") == std::string::npos, "codegen: no literal backslash-n in switch/for");
    CHECK(cpp.find("auto* my_box = scene.createGameObject(\"my box\");") != std::string::npos,
          "codegen: node name sanitized to identifier");
    CHECK(cpp.find("setRotation(fm_euler_deg(0, 90, 0))") != std::string::npos, "codegen: rotation via Euler helper");
    CHECK(cpp.find("std::fmod(n, 3)") != std::string::npos, "codegen: % uses std::fmod");
    CHECK(cpp.find("fm_abs(-2)") != std::string::npos, "codegen: builtin abs mapped to fm_abs");
    CHECK(cpp.find("float mid = 0.0f;") != std::string::npos, "codegen: elif-assigned var declared");
    CHECK(cpp.find("float seven = 0.0f;") != std::string::npos, "codegen: case-assigned var declared");
    CHECK(cpp.find("    float tmp = 0.0f;") != std::string::npos, "codegen: function local declared");
    CHECK(cpp.find("std::printf(\"%s\\n\", std::string(greet).c_str());") != std::string::npos,
          "codegen: string variable printed with %s");
    CHECK(cpp.find("say \\\"hi\\\"") != std::string::npos, "codegen: quotes escaped in C++ literal");

    std::ofstream("/tmp/fm_script_v2_gen.cpp") << cpp;
    int rc = std::system("g++ -std=c++17 -fsyntax-only -I engine -I engine/core "
                         "/tmp/fm_script_v2_gen.cpp 2>/tmp/fm_script_v2_gen.err");
    CHECK(rc == 0, "codegen: generated C++ passes g++ -fsyntax-only");
    if (rc != 0) std::system("head -5 /tmp/fm_script_v2_gen.err");
}

static void testInterpreter() {
    // Recursion + functions
    {
        fm::ScriptInterpreter in;
        in.setCaptureOutput(true);
        CHECK(in.load("func fib(n)\n  if n < 2 then\n    return n\n  end\n"
                      "  return fib(n - 1) + fib(n - 2)\nend\nset r fib(15)\n") && in.run(),
              "interp: fib runs");
        CHECK(near(in.getGlobal("r").asNumber(), 610), "interp: fib(15) = 610");
        bool ok = false;
        CHECK(near(in.call("fib", {fm::ScriptValue(10)}, &ok).asNumber(), 55) && ok,
              "interp: call() from C++");
    }
    // Loops, break/continue, inclusive for, while
    CHECK(near(runGet("for i from 1 to 5\n  set s s + i\nend\n", "s").asNumber(), 15), "interp: for is inclusive");
    CHECK(near(runGet("set i 0\nwhile i < 100\n  set i i + 1\n  if i == 7 then\n    break\n  end\nend\n", "i").asNumber(), 7),
          "interp: while + break");
    CHECK(near(runGet("for i from 1 to 6\n  if i % 2 == 0 then\n    continue\n  end\n  set s s + i\nend\n", "s").asNumber(), 9),
          "interp: continue skips evens (1+3+5)");
    CHECK(near(runGet("repeat 4\n  set c c + 2\nend\n", "c").asNumber(), 8), "interp: repeat");
    // Legacy if + elif/else
    CHECK(near(runGet("set x 3\nif x 5 then\n  set r 1\nelif x 2 then\n  set r 2\nelse\n  set r 3\nend\n", "r").asNumber(), 2),
          "interp: legacy if/elif chain");
    // Switch
    CHECK(near(runGet("set d 2\nswitch d\ncase 1:\n  set r 10\ncase 2:\n  set r 20\ndefault:\n  set r 99\nend\n", "r").asNumber(), 20),
          "interp: switch case");
    CHECK(near(runGet("set d 5\nswitch d\ncase 1:\n  set r 10\ndefault:\n  set r 99\nend\n", "r").asNumber(), 99),
          "interp: switch default");
    // Strings
    CHECK(runGet("set n \"FM\"\nset s \"hi \" + n + \" \" + 3\n", "s").toString() == "hi FM 3", "interp: string concat");
    CHECK(runGet("set s fm_upper(\"abc\")\n", "s").toString() == "ABC", "interp: fm_upper");
    CHECK(runGet("set b contains(\"engine\", \"gin\")\n", "b").truthy(), "interp: contains");
    // Arrays
    {
        fm::ScriptInterpreter in;
        in.setCaptureOutput(true);
        CHECK(in.load("array a\narray a[2] = 5\narray a[3] = a[2] * 2\n") && in.run(), "interp: arrays run");
        const auto* a = in.getArray("a");
        CHECK(a && a->size() == 10 && near((*a)[3], 10), "interp: array values");
        CHECK(in.load("array a[10] = 1\n") && !in.run(), "interp: array out of bounds is an error");
        CHECK(!in.errors().empty() && in.errors()[0].message.find("out of bounds") != std::string::npos,
              "interp: out-of-bounds message");
    }
    // Print capture
    {
        fm::ScriptInterpreter in;
        in.setCaptureOutput(true);
        CHECK(in.load("print \"hello\"\nset x 2.5\nprint x\nprint 4\nprint \"n=\" + 4\n") && in.run(), "interp: print runs");
        CHECK(in.output().size() == 4 && in.output()[0] == "hello" && in.output()[1] == "2.5" &&
              in.output()[2] == "4" && in.output()[3] == "n=4", "interp: print output");
    }
    // Safety: infinite loop, recursion, division by zero (with line numbers)
    {
        fm::ScriptInterpreter in;
        in.setCaptureOutput(true);
        in.setMaxSteps(10000);
        CHECK(in.load("set i 0\nwhile 1\n  set i i + 1\nend\n") && !in.run(), "interp: infinite loop aborted");
        CHECK(!in.errors().empty() && in.errors()[0].message.find("infinite loop") != std::string::npos,
              "interp: step-limit message");
        CHECK(in.load("func f(n)\n  return f(n + 1)\nend\nset x f(0)\n") && !in.run(), "interp: runaway recursion aborted");
        CHECK(!in.errors().empty() && in.errors()[0].message.find("stack overflow") != std::string::npos,
              "interp: stack-overflow message");
        CHECK(in.load("set a 1\nset b 0\nset c a / b\n") && !in.run(), "interp: runtime division by zero");
        CHECK(!in.errors().empty() && in.errors()[0].line == 3, "interp: error reports line 3");
    }
    // Functions do not see main's locals (matches generated C++)
    CHECK(near(runGet("set g 5\nfunc f()\n  return g\nend\nset r f()\n", "r").asNumber(), 0),
          "interp: function scope is isolated");
    // delta + per-frame update function
    {
        fm::ScriptInterpreter in;
        in.setCaptureOutput(true);
        CHECK(in.load("func update(dt)\n  return dt * 2\nend\nset t delta\n"), "interp: update script loads");
        in.setDelta(0.25f);
        CHECK(in.run() && near(in.getGlobal("t").asNumber(), 0.25f), "interp: delta keyword");
        CHECK(near(in.call("update", {fm::ScriptValue(0.5f)}).asNumber(), 1.0f), "interp: update(dt)");
    }
    // Hot reload keeps globals; native functions
    {
        fm::ScriptInterpreter in;
        in.setCaptureOutput(true);
        in.load("set score 41\n");
        in.run();
        CHECK(in.reload("func bump()\n  return 1\nend\n") && near(in.getGlobal("score").asNumber(), 41),
              "interp: reload keeps globals");
        in.registerFunction("twice", [](const std::vector<fm::ScriptValue>& a) {
            return fm::ScriptValue(a.empty() ? 0.0f : a[0].asNumber() * 2);
        });
        CHECK(in.load("set z twice(21)\n") && in.run() && near(in.getGlobal("z").asNumber(), 42),
              "interp: registered native function");
        CHECK(in.load("set q nosuch(1)\n") && !in.run(), "interp: unknown function is an error");
        CHECK(!in.load("set x (1 + \n"), "interp: syntax errors reported by load()");
    }
    // Engine bridge: drive a real GameScene
    {
        fm::GameScene scene;
        fm::GameSceneScriptHost host(scene);
        fm::ScriptInterpreter in;
        in.setCaptureOutput(true);
        in.setHost(&host);
        CHECK(in.load("start engine\ncreate node \"box\"\nset position 1 2 3\nset velocity 0 -1 0\n") && in.run(),
              "interp: engine statements run");
        fm::GameObject* box = scene.getNode("box");
        CHECK(box != nullptr, "interp: node created in GameScene");
        CHECK(box && near(box->position().y, 2) && near(box->position().z, 3), "interp: position applied");
        CHECK(scene.isStarted(), "interp: scene started");
        CHECK(in.load("stop\n") && in.run() && !scene.isStarted(), "interp: stop stops the scene");
        CHECK(in.load("get node \"missing\"\n") && !in.run(), "interp: missing node is a runtime error");
        CHECK(in.load("set position 1 1 1\n") && !in.run(), "interp: set without node is an error");
    }
}

int main() {
    testPrecedence();
    testLexing();
    testAnalyzer();
    testCodegenCompiles();
    testInterpreter();
    std::printf("\nFM Script v2 test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
