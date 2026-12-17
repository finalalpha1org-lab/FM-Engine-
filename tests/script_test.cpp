// FM Script test: lexer, parser, codegen, autocomplete.
#include <scripting/Script.h>
#include <scripting/Native.h>
#include <cstdio>
#include <fstream>
#include <sstream>
static int gPass=0,gFail=0;
#define CHECK(c,m) do{if(c)++gPass;else{++gFail;std::printf("FAIL:%s\n",m);}}while(0)

int main(){
    { // 1. Compile valid script, check C++ output contains expected calls
        fm::ScriptCompiler comp;
        std::string src =
            "start engine\n"
            "create node \"player\"\n"
            "set position 10 0 0\n"
            "set velocity 0 5 0\n";
        CHECK(comp.compile(src), "script: compile valid script");
        CHECK(comp.errors().empty(), "script: no errors");
        std::string cpp = comp.cppSource();
        CHECK(cpp.find("scene.start()") != std::string::npos, "script: generates scene.start()");
        CHECK(cpp.find("createGameObject(\"player\")") != std::string::npos,
              "script: generates createGameObject");
        CHECK(cpp.find("setPosition") != std::string::npos, "script: generates setPosition");
        CHECK(cpp.find("setVelocity") != std::string::npos, "script: generates setVelocity");
        CHECK(cpp.find("fm::Vec3(10") != std::string::npos, "script: generates Vec3 with numbers");
    }
    { // 2. Syntax error: missing string after create node
        fm::ScriptCompiler comp;
        std::string src = "create node\n";
        CHECK(!comp.compile(src), "script: syntax error detected");
        CHECK(!comp.errors().empty(), "script: error recorded");
    }
    { // 3. Comments are ignored
        fm::ScriptCompiler comp;
        std::string src =
            "// This is a comment\n"
            "start engine  // inline comment\n"
            "run\n";
        CHECK(comp.compile(src), "script: comments ignored");
        CHECK(comp.cppSource().find("scene.start()") != std::string::npos,
              "script: start engine compiled");
    }
    { // 4. Get node
        fm::ScriptCompiler comp;
        std::string src = "get node \"enemy\"\n";
        CHECK(comp.compile(src), "script: get node compiles");
        CHECK(comp.cppSource().find("getNode(\"enemy\")") != std::string::npos,
              "script: generates getNode");
    }
    { // 5. Stop and run
        fm::ScriptCompiler comp;
        std::string src = "stop\nrun\n";
        CHECK(comp.compile(src), "script: stop+run compiles");
        CHECK(comp.cppSource().find("scene.stop()") != std::string::npos,
              "script: generates stop");
    }
    { // 6. If/then/end
        fm::ScriptCompiler comp;
        std::string src =
            "create node \"a\"\n"
            "if health 100\n"
            "then\n"
            "set position 1 2 3\n"
            "end\n";
        CHECK(comp.compile(src), "script: if/then/end compiles");
        CHECK(comp.cppSource().find("if (health > 100)") != std::string::npos,
              "script: generates if condition");
    }
    { // 7. Autocomplete: empty input suggests keywords
        fm::ScriptCompiler comp;
        std::vector<std::string> sug = comp.suggest("", 0);
        CHECK(sug.size() > 0, "script: autocomplete empty suggests");
        bool hasStart=false;
        for(auto& s:sug) if(s=="start") hasStart=true;
        CHECK(hasStart, "script: autocomplete includes start");
    }
    { // 8. Autocomplete: after "set " suggests properties
        fm::ScriptCompiler comp;
        std::vector<std::string> sug = comp.suggest("set ", 4);
        bool hasPos=false;
        for(auto& s:sug) if(s=="position") hasPos=true;
        CHECK(hasPos, "script: autocomplete includes position");
    }
    { // 9. Generated C++ actually compiles + runs (write to temp, compile)
        fm::ScriptCompiler comp;
        std::string src =
            "start engine\n"
            "create node \"box\"\n"
            "set position 0 5 0\n";
        CHECK(comp.compile(src), "script: compile for runtime test");
        std::ofstream out("/tmp/generated_script.cpp");
        out << comp.cppSource();
        out.close();
        // Compile the generated code
        int rc = system("g++ -std=c++17 -I engine -I engine/core /tmp/generated_script.cpp -o /tmp/generated_script 2>/tmp/gen_err.txt");
        CHECK(rc == 0, "script: generated C++ compiles");
    }
    { // 10. Multi-arg set with 1 and 2 numbers
        fm::ScriptCompiler comp;
        std::string src = "create node \"n\"\nset position 5\nset velocity 1 2\n";
        CHECK(comp.compile(src), "script: partial vec compiles");
        CHECK(comp.cppSource().find("fm::Vec3(5") != std::string::npos,
              "script: 1-number vec");
        CHECK(comp.cppSource().find("fm::Vec3(1, 2, 0)") != std::string::npos,
              "script: 2-number vec");
    }
    // 11. Variable assignment: set x 10
    { fm::ScriptCompiler comp;
      std::string src = "set x 10\n";
      CHECK(comp.compile(src), "script: var: set x 10 compiles");
      CHECK(comp.cppSource().find("float x = 0.0f;") != std::string::npos,
            "script: var: x declared");
      CHECK(comp.cppSource().find("x = 10;") != std::string::npos,
            "script: var: x assigned 10"); }

    // 12. Variable with math expression: set y x + 5
    { fm::ScriptCompiler comp;
      std::string src = "set x 10\nset y x + 5\n";
      CHECK(comp.compile(src), "script: var: set y x + 5 compiles");
      CHECK(comp.cppSource().find("float x = 0.0f;") != std::string::npos,
            "script: var: x declared");
      CHECK(comp.cppSource().find("float y = 0.0f;") != std::string::npos,
            "script: var: y declared");
      CHECK(comp.cppSource().find("y = (x + 5);") != std::string::npos,
            "script: var: y = x + 5"); }

    // 13. Multi-operator expression: set z x * 2 - 3
    { fm::ScriptCompiler comp;
      std::string src = "set x 10\nset z x * 2 - 3\n";
      CHECK(comp.compile(src), "script: var: multi-op compiles");
      CHECK(comp.cppSource().find("z = ((x * 2) - 3);") != std::string::npos,
            "script: var: z = (x*2) - 3"); }

    // 14. Division
    { fm::ScriptCompiler comp;
      std::string src = "set a 10\nset b a / 2\n";
      CHECK(comp.compile(src), "script: var: division compiles");
      CHECK(comp.cppSource().find("b = (a / 2);") != std::string::npos,
            "script: var: b = a / 2"); }

    // 15. Subtraction
    { fm::ScriptCompiler comp;
      std::string src = "set a 10\nset b a - 3\n";
      CHECK(comp.compile(src), "script: var: subtraction compiles");
      CHECK(comp.cppSource().find("b = (a - 3);") != std::string::npos,
            "script: var: b = a - 3"); }

    // 16. Variable used in if condition
    { fm::ScriptCompiler comp;
      std::string src =
          "set health 50\n"
          "if health 100\n"
          "then\n"
          "set x 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: var: if with var compiles");
      CHECK(comp.cppSource().find("float health = 0.0f;") != std::string::npos,
            "script: var: health declared once (not duplicated)");
      // Count declarations — should be exactly 1
      int count = 0;
      auto pos = comp.cppSource().find("float health = 0.0f;");
      while (pos != std::string::npos) { ++count; pos = comp.cppSource().find("float health = 0.0f;", pos + 1); }
      CHECK(count == 1, "script: var: health declared exactly once");
    }

    // 17. Generated C++ with variables compiles (vars + node create + vec3 set)
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 10\n"
          "set y x + 5\n"
          "create node \"n\"\n"
          "set position 1 2 3\n"
          "if x 10\n"
          "then\n"
          "set z 99\n"
          "end\n";
      CHECK(comp.compile(src), "script: var: mixed script compiles");
      std::ofstream out("/tmp/generated_var.cpp");
      out << comp.cppSource();
      out.close();
      int rc = system("g++ -std=c++17 -I engine -I engine/core /tmp/generated_var.cpp -o /tmp/generated_var 2>/tmp/gen_var_err.txt");
      CHECK(rc == 0, "script: var: generated C++ compiles"); }

    // 18. Syntax error: missing expression after set
    { fm::ScriptCompiler comp;
      std::string src = "set x\n";
      CHECK(!comp.compile(src), "script: var: syntax error on missing expr"); }

    // 19. Expression with parentheses-free chain: x + 5 * 2 (precedence)
    { fm::ScriptCompiler comp;
      std::string src = "set x 10\nset y x + 5 * 2\n";
      CHECK(comp.compile(src), "script: var: precedence compiles");
      // * binds tighter, so: (x + (5 * 2))
      CHECK(comp.cppSource().find("y = (x + (5 * 2));") != std::string::npos,
            "script: var: * before + precedence"); }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail==0?0:1;
}
