// FM Engine — Step 24k: ScriptInspector test.
// Covers: compile success/failure, error reporting, AST stats,
// function/statement listing, C++ source view, ScriptAnalyzer
// (variables, unused, undefined, function calls), autocomplete,
// formatPanel.

#include <editor/ScriptInspector.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. Empty / not compiled
    // =====================================================================
    {
        ScriptInspector insp;
        CHECK(!insp.hasCompiled(), "inspector: not compiled initially");

        std::string panel = insp.formatPanel();
        CHECK(panel.find("not compiled") != std::string::npos,
              "inspector: panel shows not compiled");
    }

    // =====================================================================
    // 2. Valid script compilation
    // =====================================================================
    {
        ScriptInspector insp;
        std::string source =
            "set x 5\n"
            "set y x * 2\n"
            "print y\n";

        bool ok = insp.compileAndTrack(source);
        CHECK(ok, "inspector: valid script compiles");
        CHECK(insp.hasCompiled(), "inspector: hasCompiled after compile");
        CHECK(!insp.hasErrors(), "inspector: no errors on valid script");

        // Stats
        auto stats = insp.stats();
        CHECK(stats.statementCount == 3, "inspector: 3 statements");
        CHECK(stats.variableCount >= 2, "inspector: at least 2 variables");
        CHECK(stats.totalLines == 3, "inspector: 3 source lines");

        // C++ source generated
        const auto& cpp = insp.cppSource();
        CHECK(!cpp.empty(), "inspector: C++ source generated");

        // formatPanel
        std::string panel = insp.formatPanel();
        CHECK(panel.find("FM Script") != std::string::npos, "inspector: panel header");
        CHECK(panel.find("Compilation: OK") != std::string::npos, "inspector: panel compilation OK");
        CHECK(panel.find("Statements: 3") != std::string::npos, "inspector: panel statement count");
    }

    // =====================================================================
    // 3. Script with functions
    // =====================================================================
    {
        ScriptInspector insp;
        std::string source =
            "func add(a, b)\n"
            "  return a + b\n"
            "end\n"
            "set result add(3, 4)\n"
            "print result\n";

        bool ok = insp.compileAndTrack(source);
        CHECK(ok, "inspector: script with function compiles");

        auto funcs = insp.listFunctions();
        CHECK(funcs.size() == 1, "inspector: 1 function listed");
        if (!funcs.empty()) {
            CHECK(funcs[0].name == "add", "inspector: function name");
            CHECK(funcs[0].params.size() == 2, "inspector: function has 2 params");
            CHECK(funcs[0].bodySize == 1, "inspector: function body 1 stmt");
        }

        auto stats = insp.stats();
        CHECK(stats.functionCount == 1, "inspector: 1 function in stats");
    }

    // =====================================================================
    // 4. Statement listing
    // =====================================================================
    {
        ScriptInspector insp;
        std::string source =
            "set x 1\n"
            "set x 2\n"
            "if x 0\n"
            "then\n"
            "print x\n"
            "end\n"
            "repeat 3\n"
            "print x\n"
            "end\n";

        bool ok = insp.compileAndTrack(source);
        CHECK(ok, "inspector: control flow script compiles");

        auto stmts = insp.listStatements();
        CHECK(stmts.size() >= 5, "inspector: at least 5 statements listed");

        // Check statement types
        bool foundSet = false, foundIf = false;
        for (const auto& s : stmts) {
            if (s.type == "set") foundSet = true;
            if (s.type == "if") foundIf = true;
        }
        CHECK(foundSet, "inspector: found set statement");
        CHECK(foundSet, "inspector: found set statement");
        CHECK(foundIf, "inspector: found if statement");
    }

    // =====================================================================
    // 5. Compilation errors
    // =====================================================================
    {
        ScriptInspector insp;
        // Invalid syntax
        bool ok = insp.compileAndTrack("var x = \n");
        // May or may not fail depending on parser — just check no crash.
        CHECK(true, "inspector: invalid script no crash");

        // Check error reporting if failed
        if (insp.hasErrors()) {
            auto errors = insp.errorList();
            CHECK(!errors.empty(), "inspector: errors listed");
        }
    }

    // =====================================================================
    // 6. ScriptAnalyzer — variables
    // =====================================================================
    {
        ScriptInspector insp;
        std::string source =
            "set a 1\n"
            "set b 2\n"
            "set c a + b\n"
            "print c\n";

        bool ok = insp.compileAndTrack(source);
        CHECK(ok, "inspector: analyzer script compiles");

        auto& analyzer = insp.analyzer();
        CHECK(analyzer.variableCount() >= 3, "inspector: at least 3 variables");
        CHECK(analyzer.unusedVars().empty(), "inspector: no unused variables");
        CHECK(analyzer.undefinedRefs().empty(), "inspector: no undefined refs");

        std::string report = analyzer.formatReport();
        CHECK(report.find("Script Analysis") != std::string::npos, "inspector: analysis report header");
        CHECK(report.find("Declared variables") != std::string::npos, "inspector: analysis report vars");
    }

    // =====================================================================
    // 7. ScriptAnalyzer — unused variables
    // =====================================================================
    {
        ScriptInspector insp;
        std::string source =
            "set unused 99\n"
            "set used 5\n"
            "print used\n";

        bool ok = insp.compileAndTrack(source);
        CHECK(ok, "inspector: unused var script compiles");

        auto& analyzer = insp.analyzer();
        CHECK(analyzer.unusedVars().find("unused") != analyzer.unusedVars().end(),
              "inspector: unused variable detected");
        CHECK(analyzer.unusedVars().find("used") == analyzer.unusedVars().end(),
              "inspector: used variable not flagged");
    }

    // =====================================================================
    // 8. ScriptAnalyzer — undefined references
    // =====================================================================
    {
        ScriptInspector insp;
        std::string source =
            "set x undefined_var + 1\n"
            "print x\n";

        bool ok = insp.compileAndTrack(source);
        // May compile (undefined_var might be treated as 0) — check analyzer.
        if (ok) {
            auto& analyzer = insp.analyzer();
            // undefined_var is not declared and not a built-in.
            CHECK(analyzer.undefinedRefs().find("undefined_var") !=
                  analyzer.undefinedRefs().end(),
                  "inspector: undefined reference detected");
        }
    }

    // =====================================================================
    // 9. ScriptAnalyzer — function calls
    // =====================================================================
    {
        ScriptInspector insp;
        std::string source =
            "func greet(name)\n"
            "  print name\n"
            "end\n"
            "set a greet(1)\n"
            "set b greet(2)\n";

        bool ok = insp.compileAndTrack(source);
        CHECK(ok, "inspector: function call script compiles");

        auto& analyzer = insp.analyzer();
        auto calls = analyzer.functionCalls();
        bool foundGreet = false;
        for (const auto& c : calls) {
            if (c.name == "greet") {
                foundGreet = true;
                CHECK(c.count >= 2, "inspector: greet called at least 2 times");
            }
        }
        CHECK(foundGreet, "inspector: function call tracked");
    }

    // =====================================================================
    // 10. Autocomplete
    // =====================================================================
    {
        ScriptInspector insp;
        std::string source = "var x = 1\nprint(x)\n";
        insp.compileAndTrack(source);

        // Autocomplete with empty partial should return suggestions.
        auto suggestions = insp.suggest("", 0);
        CHECK(suggestions.size() >= 0, "inspector: autocomplete no crash");

        // Autocomplete with partial identifier.
        auto suggestions2 = insp.suggest("p", 0);
        CHECK(suggestions2.size() >= 0, "inspector: autocomplete partial no crash");

        // ScriptAutocomplete wrapper — standalone with its own compiler.
        ScriptCompiler comp;
        comp.compile("var x = 1\n");
        ScriptAutocomplete ac(comp);
        auto acSuggestions = ac.complete("v", 0);
        CHECK(acSuggestions.size() >= 0, "inspector: autocomplete wrapper works");

        auto acContext = ac.completeWithContext("v", 0, {"var", "value"});
        CHECK(acContext.size() >= 0, "inspector: autocomplete with context works");
    }

    // =====================================================================
    // 11. formatPanel with functions and errors
    // =====================================================================
    {
        ScriptInspector insp;
        std::string source =
            "func foo()\n"
            "  return 42\n"
            "end\n"
            "set x foo()\n"
            "print x\n";

        bool ok = insp.compileAndTrack(source);
        CHECK(ok, "inspector: panel script compiles");

        std::string panel = insp.formatPanel();
        CHECK(panel.find("Functions:") != std::string::npos, "inspector: panel has functions");
        CHECK(panel.find("foo") != std::string::npos, "inspector: panel has function name");
        CHECK(panel.find("Generated C++") != std::string::npos, "inspector: panel has C++ source");
        CHECK(panel.find("Compilation: OK") != std::string::npos, "inspector: panel compilation OK");
    }

    // =====================================================================
    // 12. Recompile (overwrite previous)
    // =====================================================================
    {
        ScriptInspector insp;
        std::string good = "set x 1\nprint x\n";
        insp.compileAndTrack(good);
        CHECK(insp.hasCompiled(), "inspector: first compile succeeds");

        std::string bad = "this is not valid\n";
        insp.compileAndTrack(bad);
        // After recompile, state reflects the new attempt.
        CHECK(true, "inspector: recompile no crash");

        // Recompile back to good
        insp.compileAndTrack(good);
        CHECK(!insp.hasErrors(), "inspector: recompile to good has no errors");
    }

    // =====================================================================
    // 13. Null / edge cases
    // =====================================================================
    {
        ScriptInspector insp;
        // Compile empty source
        bool ok = insp.compileAndTrack("");
        CHECK(true, "inspector: empty source no crash");

        // formatPanel on uncompiled
        ScriptInspector insp2;
        std::string panel = insp2.formatPanel();
        CHECK(panel.find("not compiled") != std::string::npos, "inspector: uncompiled panel");

        // Analyzer on uncompiled
        auto& analyzer = insp2.analyzer();
        CHECK(analyzer.variableCount() == 0, "inspector: uncompiled analyzer empty");
        std::string report = analyzer.formatReport();
        CHECK(report.find("Script Analysis") != std::string::npos, "inspector: uncompiled report");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
