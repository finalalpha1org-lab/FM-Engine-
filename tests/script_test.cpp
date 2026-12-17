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

    // === Loops ===

    // 20. repeat loop basic
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 0\n"
          "repeat 5\n"
          "  set x x + 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: loop: repeat 5 compiles");
      CHECK(comp.cppSource().find("for (int _i = 0; _i < 5; ++_i)") != std::string::npos,
            "script: loop: repeat generates for loop"); }

    // 21. repeat loop nested in if
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 0\n"
          "if x 10\n"
          "then\n"
          "  repeat 3\n"
          "    set x x + 1\n"
          "  end\n"
          "end\n";
      CHECK(comp.compile(src), "script: loop: repeat inside if compiles");
      CHECK(comp.cppSource().find("for (int _i = 0; _i < 3; ++_i)") != std::string::npos,
            "script: loop: repeat inside if generates for loop"); }

    // 22. while loop
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 0\n"
          "while x < 10\n"
          "  set x x + 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: loop: while compiles");
      CHECK(comp.cppSource().find("while ((x < 10))") != std::string::npos,
            "script: loop: while generates while loop"); }

    // 23. while with > operator
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 20\n"
          "while x > 5\n"
          "  set x x - 2\n"
          "end\n";
      CHECK(comp.compile(src), "script: loop: while > compiles");
      CHECK(comp.cppSource().find("while ((x > 5))") != std::string::npos,
            "script: loop: while > generates while loop"); }

    // 24. repeat variable inside loop body
    { fm::ScriptCompiler comp;
      std::string src =
          "set total 0\n"
          "repeat 4\n"
          "  set total total + 2\n"
          "end\n";
      CHECK(comp.compile(src), "script: loop: repeat with accumulation compiles");
      CHECK(comp.cppSource().find("for (int _i = 0; _i < 4; ++_i)") != std::string::npos,
            "script: loop: repeat 4 generates for loop"); }

    // 25. Syntax error: repeat missing count
    { fm::ScriptCompiler comp;
      std::string src = "repeat\n  set x 1\n  end\n";
      CHECK(!comp.compile(src), "script: loop: syntax error on missing count"); }

    // === Functions ===

    // 26. Function definition with params + return
    { fm::ScriptCompiler comp;
      std::string src =
          "func add(a, b)\n"
          "  return a + b\n"
          "end\n";
      CHECK(comp.compile(src), "script: func: add compiles");
      CHECK(comp.cppSource().find("float add(float a, float b)") != std::string::npos,
            "script: func: add signature generated");
      CHECK(comp.cppSource().find("return (a + b);") != std::string::npos,
            "script: func: add return generated"); }

    // 27. Function call in set
    { fm::ScriptCompiler comp;
      std::string src =
          "func add(a, b)\n"
          "  return a + b\n"
          "end\n"
          "set result add(3, 4)\n";
      CHECK(comp.compile(src), "script: func: call in set compiles");
      CHECK(comp.cppSource().find("result = add(3, 4);") != std::string::npos,
            "script: func: call generates call expression"); }

    // 28. Function with multiple params
    { fm::ScriptCompiler comp;
      std::string src =
          "func multiply(a, b, c)\n"
          "  return a * b * c\n"
          "end\n";
      CHECK(comp.compile(src), "script: func: multiply 3 params compiles");
      CHECK(comp.cppSource().find("float multiply(float a, float b, float c)") != std::string::npos,
            "script: func: multiply signature generated"); }

    // 29. Function with no params
    { fm::ScriptCompiler comp;
      std::string src =
          "func getTen()\n"
          "  return 10\n"
          "end\n"
          "set x getTen()\n";
      CHECK(comp.compile(src), "script: func: no params compiles");
      CHECK(comp.cppSource().find("float getTen()") != std::string::npos,
            "script: func: getTen signature generated"); }

    // 30. Function called inside loop
    { fm::ScriptCompiler comp;
      std::string src =
          "func inc(v)\n"
          "  return v + 1\n"
          "end\n"
          "set x 0\n"
          "repeat 3\n"
          "  set x inc(x)\n"
          "end\n";
      CHECK(comp.compile(src), "script: func: call inside loop compiles");
      CHECK(comp.cppSource().find("x = inc(x);") != std::string::npos,
            "script: func: call inside loop generates call"); }

    // 31. Function with expression in return
    { fm::ScriptCompiler comp;
      std::string src =
          "func square(n)\n"
          "  return n * n\n"
          "end\n";
      CHECK(comp.compile(src), "script: func: expression return compiles");
      CHECK(comp.cppSource().find("return (n * n);") != std::string::npos,
            "script: func: square return generated"); }

    // 32. Generated C++ with loops + functions compiles
    { fm::ScriptCompiler comp;
      std::string src =
          "func add(a, b)\n"
          "  return a + b\n"
          "end\n"
          "set x 0\n"
          "repeat 5\n"
          "  set x add(x, 1)\n"
          "end\n"
          "while x < 20\n"
          "  set x x + 2\n"
          "end\n";
      CHECK(comp.compile(src), "script: func+loop: full script compiles");
      std::ofstream out("/tmp/generated_loop_func.cpp");
      out << comp.cppSource();
      out.close();
      int rc = system("g++ -std=c++17 -I engine -I engine/core /tmp/generated_loop_func.cpp -o /tmp/generated_loop_func 2>/tmp/gen_lf_err.txt");
      CHECK(rc == 0, "script: func+loop: generated C++ compiles"); }

    // 33. Syntax error: func missing name
    { fm::ScriptCompiler comp;
      std::string src = "func\n  return 1\n  end\n";
      CHECK(!comp.compile(src), "script: func: syntax error on missing name"); }

    // === Comparisons & Logical ===

    // 34. if with <= comparison
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 5\n"
          "if x <= 10\n"
          "then\n"
          "  set y 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: cmp: if x <= 10 compiles");
      CHECK(comp.cppSource().find("if ((x <= 10))") != std::string::npos,
            "script: cmp: <= generates comparison"); }

    // 35. if with >= comparison
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 10\n"
          "if x >= 5\n"
          "then\n"
          "  set y 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: cmp: if x >= 5 compiles");
      CHECK(comp.cppSource().find("if ((x >= 5))") != std::string::npos,
            "script: cmp: >= generates comparison"); }

    // 36. if with == comparison
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 10\n"
          "if x == 10\n"
          "then\n"
          "  set y 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: cmp: if x == 10 compiles");
      CHECK(comp.cppSource().find("if ((x == 10))") != std::string::npos,
            "script: cmp: == generates comparison"); }

    // 37. if with != comparison
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 5\n"
          "if x != 10\n"
          "then\n"
          "  set y 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: cmp: if x != 10 compiles");
      CHECK(comp.cppSource().find("if ((x != 10))") != std::string::npos,
            "script: cmp: != generates comparison"); }

    // 38. if with && logical
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 5\n"
          "if x >= 0 && x <= 10\n"
          "then\n"
          "  set y 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: cmp: if with && compiles");
      CHECK(comp.cppSource().find("if (((x >= 0) && (x <= 10)))") != std::string::npos,
            "script: cmp: && generates logical and"); }

    // 39. if with || logical
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 5\n"
          "if x < 0 || x > 10\n"
          "then\n"
          "  set y 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: cmp: if with || compiles");
      CHECK(comp.cppSource().find("if (((x < 0) || (x > 10)))") != std::string::npos,
            "script: cmp: || generates logical or"); }

    // 40. while with <= comparison
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 0\n"
          "while x <= 10\n"
          "  set x x + 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: cmp: while x <= 10 compiles");
      CHECK(comp.cppSource().find("while ((x <= 10))") != std::string::npos,
            "script: cmp: while <= generates comparison"); }

    // 41. while with == and &&
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 0\n"
          "while x < 5 && x != 3\n"
          "  set x x + 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: cmp: while with && and != compiles");
      CHECK(comp.cppSource().find("while (((x < 5) && (x != 3)))") != std::string::npos,
            "script: cmp: while compound condition"); }

    // === Print ===

    // 42. print string
    { fm::ScriptCompiler comp;
      std::string src = "print \"Hello\"\n";
      CHECK(comp.compile(src), "script: print: string compiles");
      CHECK(comp.cppSource().find("std::printf(\"%s\\n\", \"Hello\");") != std::string::npos,
            "script: print: string generates printf %s"); }

    // 43. print expression
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 42\n"
          "print x\n";
      CHECK(comp.compile(src), "script: print: expression compiles");
      CHECK(comp.cppSource().find("std::printf(\"%f\\n\", x);") != std::string::npos,
            "script: print: expression generates printf %f"); }

    // 44. print in function
    { fm::ScriptCompiler comp;
      std::string src =
          "func greet()\n"
          "  print \"hi\"\n"
          "  return 0\n"
          "end\n";
      CHECK(comp.compile(src), "script: print: in function compiles");
      CHECK(comp.cppSource().find("std::printf(\"%s\\n\", \"hi\");") != std::string::npos,
            "script: print: in function generates printf"); }

    // === Arrays ===

    // 45. array declaration
    { fm::ScriptCompiler comp;
      std::string src = "array scores\n";
      CHECK(comp.compile(src), "script: array: declaration compiles");
      CHECK(comp.cppSource().find("std::vector<float> scores(10);") != std::string::npos,
            "script: array: declaration generates vector"); }

    // 46. array set index
    { fm::ScriptCompiler comp;
      std::string src = "array scores\narray scores[0] 42\n";
      CHECK(comp.compile(src), "script: array: set index compiles");
      CHECK(comp.cppSource().find("scores[0] = 42;") != std::string::npos,
            "script: array: set index generates assignment"); }

    // 47. array set index with expression
    { fm::ScriptCompiler comp;
      std::string src =
          "set x 10\n"
          "array data\n"
          "array data[1] x + 5\n";
      CHECK(comp.compile(src), "script: array: set index expr compiles");
      CHECK(comp.cppSource().find("data[1] = (x + 5);") != std::string::npos,
            "script: array: set index expr generates"); }

    // 48. array access in expression
    { fm::ScriptCompiler comp;
      std::string src =
          "array scores\n"
          "array scores[0] 10\n"
          "array scores[1] 20\n"
          "set total scores[0] + scores[1]\n";
      CHECK(comp.compile(src), "script: array: access in expr compiles");
      CHECK(comp.cppSource().find("total = (scores[0] + scores[1]);") != std::string::npos,
            "script: array: access generates index expression"); }

    // 49. array in loop
    { fm::ScriptCompiler comp;
      std::string src =
          "array data\n"
          "set i 0\n"
          "while i < 5\n"
          "  array data[i] i * 2\n"
          "  set i i + 1\n"
          "end\n";
      CHECK(comp.compile(src), "script: array: in loop compiles");
      CHECK(comp.cppSource().find("data[i] = (i * 2);") != std::string::npos,
            "script: array: in loop generates index expr"); }

    // 50. array in function
    { fm::ScriptCompiler comp;
      std::string src =
          "func sumArr(arr)\n"
          "  return arr[0] + arr[1]\n"
          "end\n"
          "array nums\n"
          "array nums[0] 10\n"
          "array nums[1] 20\n"
          "set r sumArr(nums)\n";
      CHECK(comp.compile(src), "script: array: in function compiles");
      CHECK(comp.cppSource().find("return (arr[0] + arr[1]);") != std::string::npos,
            "script: array: in function generates index expr"); }

    // 51. Full script with all features compiles
    { fm::ScriptCompiler comp;
      std::string src =
          "func check(x)\n"
          "  if x <= 5 && x >= 0\n"
          "  then\n"
          "    return 1\n"
          "  else\n"
          "    return 0\n"
          "  end\n"
          "end\n"
          "print \"Start\"\n"
          "array scores\n"
          "array scores[0] 42\n"
          "set x 10\n"
          "if x == 10\n"
          "then\n"
          "  print \"match\"\n"
          "end\n"
          "set total scores[0] + 5\n"
          "print total\n";
      CHECK(comp.compile(src), "script: all: full feature script compiles");
      std::ofstream out("/tmp/generated_all.cpp");
      out << comp.cppSource();
      out.close();
      int rc = system("g++ -std=c++17 -I engine -I engine/core /tmp/generated_all.cpp -o /tmp/generated_all 2>/tmp/gen_all_err.txt");
      CHECK(rc == 0, "script: all: generated C++ compiles"); }

    // === Compound Assignments ===

    { // 52. += compound assignment
        fm::ScriptCompiler comp;
        std::string src = "set x 5\nset x += 3\n";
        CHECK(comp.compile(src), "script: compound: x += 3 compiles");
        CHECK(comp.cppSource().find("x += 3;") != std::string::npos,
              "script: compound: += generates x += 3");
    }
    { // 53. -= compound assignment
        fm::ScriptCompiler comp;
        std::string src = "set x 10\nset x -= 4\n";
        CHECK(comp.compile(src), "script: compound: x -= 4 compiles");
        CHECK(comp.cppSource().find("x -= 4;") != std::string::npos,
              "script: compound: -= generates x -= 4");
    }
    { // 54. *= compound assignment
        fm::ScriptCompiler comp;
        std::string src = "set x 3\nset x *= 2\n";
        CHECK(comp.compile(src), "script: compound: x *= 2 compiles");
        CHECK(comp.cppSource().find("x *= 2;") != std::string::npos,
              "script: compound: *= generates x *= 2");
    }
    { // 55. /= compound assignment
        fm::ScriptCompiler comp;
        std::string src = "set x 20\nset x /= 4\n";
        CHECK(comp.compile(src), "script: compound: x /= 4 compiles");
        CHECK(comp.cppSource().find("x /= 4;") != std::string::npos,
              "script: compound: /= generates x /= 4");
    }
    { // 56. Compound assignment with expression
        fm::ScriptCompiler comp;
        std::string src = "set x 10\nset y 3\nset x += y + 2\n";
        CHECK(comp.compile(src), "script: compound: x += y+2 compiles");
        CHECK(comp.cppSource().find("x += (y + 2);") != std::string::npos,
              "script: compound: compound with expr");
    }

    // === elif / else if ===

    { // 57. elif chain
        fm::ScriptCompiler comp;
        std::string src =
            "set x 5\n"
            "if x > 10\n"
            "then\n"
            "  set y 1\n"
            "elif x > 3\n"
            "then\n"
            "  set y 2\n"
            "else\n"
            "  set y 3\n"
            "end\n";
        CHECK(comp.compile(src), "script: elif: if/elif/else compiles");
        CHECK(comp.cppSource().find("if ((x > 10))") != std::string::npos,
              "script: elif: first if condition");
        CHECK(comp.cppSource().find("else if ((x > 3))") != std::string::npos,
              "script: elif: elif generates else if");
    }
    { // 58. elif with legacy syntax
        fm::ScriptCompiler comp;
        std::string src =
            "set x 5\n"
            "if x 10\n"
            "then\n"
            "  set y 1\n"
            "elif x 3\n"
            "then\n"
            "  set y 2\n"
            "end\n";
        CHECK(comp.compile(src), "script: elif: legacy elif compiles");
        CHECK(comp.cppSource().find("else if (x > 3)") != std::string::npos,
              "script: elif: legacy elif generates else if");
    }

    // === Loop Control (break, continue) ===

    { // 59. break in repeat loop
        fm::ScriptCompiler comp;
        std::string src =
            "set i 0\n"
            "repeat 10\n"
            "  set i i + 1\n"
            "  if i == 5\n"
            "  then\n"
            "    break\n"
            "  end\n"
            "end\n";
        CHECK(comp.compile(src), "script: break: in repeat compiles");
        CHECK(comp.cppSource().find("break;") != std::string::npos,
              "script: break: generates break statement");
    }
    { // 60. break in while loop
        fm::ScriptCompiler comp;
        std::string src =
            "set x 0\n"
            "while x < 100\n"
            "  set x x + 1\n"
            "  if x == 10\n"
            "  then\n"
            "    break\n"
            "  end\n"
            "end\n";
        CHECK(comp.compile(src), "script: break: in while compiles");
        CHECK(comp.cppSource().find("break;") != std::string::npos,
              "script: break: in while generates break");
    }
    { // 61. continue in loop
        fm::ScriptCompiler comp;
        std::string src =
            "set i 0\n"
            "repeat 10\n"
            "  set i i + 1\n"
            "  if i == 5\n"
            "  then\n"
            "    continue\n"
            "  end\n"
            "end\n";
        CHECK(comp.compile(src), "script: continue: in loop compiles");
        CHECK(comp.cppSource().find("continue;") != std::string::npos,
              "script: continue: generates continue statement");
    }

    // === String Variables / Concatenation ===

    { // 62. String variable assignment
        fm::ScriptCompiler comp;
        std::string src = "set name \"player\"\n";
        CHECK(comp.compile(src), "script: str: assignment compiles");
        CHECK(comp.cppSource().find("std::string name = \"\";") != std::string::npos,
              "script: str: declares std::string");
        CHECK(comp.cppSource().find("name = \"player\";") != std::string::npos,
              "script: str: assigns string value");
    }
    { // 63. String concatenation
        fm::ScriptCompiler comp;
        std::string src =
            "set name \"player\"\n"
            "set greet name + \" world\"\n";
        CHECK(comp.compile(src), "script: str: concat compiles");
        CHECK(comp.cppSource().find("std::string greet = \"\";") != std::string::npos,
              "script: str: concat declares string");
        CHECK(comp.cppSource().find("greet = (name + \" world\");") != std::string::npos,
              "script: str: concat generates + expression");
    }
    { // 64. String concat with two variables
        fm::ScriptCompiler comp;
        std::string src =
            "set a \"hello\"\n"
            "set b \"world\"\n"
            "set c a + b\n";
        CHECK(comp.compile(src), "script: str: concat two vars compiles");
        CHECK(comp.cppSource().find("c = (a + b);") != std::string::npos,
              "script: str: concat two vars generates +");
    }

    // === Math Helpers ===

    { // 65. abs
        fm::ScriptCompiler comp;
        std::string src = "set x fm_abs(-5)\n";
        CHECK(comp.compile(src), "script: math: abs compiles");
        CHECK(comp.cppSource().find("x = fm_abs(-5);") != std::string::npos,
              "script: math: abs generates fm_abs");
    }
    { // 66. min
        fm::ScriptCompiler comp;
        std::string src = "set x fm_min(3, 7)\n";
        CHECK(comp.compile(src), "script: math: min compiles");
        CHECK(comp.cppSource().find("x = fm_min(3, 7);") != std::string::npos,
              "script: math: min generates fm_min");
    }
    { // 67. max
        fm::ScriptCompiler comp;
        std::string src = "set x fm_max(3, 7)\n";
        CHECK(comp.compile(src), "script: math: max compiles");
        CHECK(comp.cppSource().find("x = fm_max(3, 7);") != std::string::npos,
              "script: math: max generates fm_max");
    }
    { // 68. clamp
        fm::ScriptCompiler comp;
        std::string src = "set x fm_clamp(15, 0, 10)\n";
        CHECK(comp.compile(src), "script: math: clamp compiles");
        CHECK(comp.cppSource().find("x = fm_clamp(15, 0, 10);") != std::string::npos,
              "script: math: clamp generates fm_clamp");
    }
    { // 69. sqrt
        fm::ScriptCompiler comp;
        std::string src = "set x fm_sqrt(16)\n";
        CHECK(comp.compile(src), "script: math: sqrt compiles");
        CHECK(comp.cppSource().find("x = fm_sqrt(16);") != std::string::npos,
              "script: math: sqrt generates fm_sqrt");
    }
    { // 70. Math helper in expression
        fm::ScriptCompiler comp;
        std::string src = "set x 10\nset y fm_clamp(x + 5, 0, 20)\n";
        CHECK(comp.compile(src), "script: math: clamp in expr compiles");
        CHECK(comp.cppSource().find("y = fm_clamp((x + 5), 0, 20);") != std::string::npos,
              "script: math: clamp in expr generates");
    }

    // === Engine / Gameplay Convenience ===

    { // 71. delta time access
        fm::ScriptCompiler comp;
        std::string src = "set d delta\n";
        CHECK(comp.compile(src), "script: engine: delta compiles");
        CHECK(comp.cppSource().find("d = static_cast<float>(deltaTime);") != std::string::npos,
              "script: engine: delta generates deltaTime cast");
    }
    { // 72. delta in expression
        fm::ScriptCompiler comp;
        std::string src = "set x delta * 2\n";
        CHECK(comp.compile(src), "script: engine: delta in expr compiles");
        CHECK(comp.cppSource().find("x = (static_cast<float>(deltaTime) * 2);") != std::string::npos,
              "script: engine: delta in expr generates");
    }
    { // 73. Generated C++ with all new features compiles
        fm::ScriptCompiler comp;
        std::string src =
            "set x 10\n"
            "set x += 5\n"
            "set name \"player\"\n"
            "set greet name + \"!\"\n"
            "set i 0\n"
            "repeat 5\n"
            "  set i i + 1\n"
            "  if i == 3\n"
            "  then\n"
            "    set y fm_clamp(x, 0, 20)\n"
            "    break\n"
            "  elif i == 2\n"
            "  then\n"
            "    continue\n"
            "  end\n"
            "end\n"
            "set d delta\n"
            "print greet\n";
        CHECK(comp.compile(src), "script: all: full feature script compiles");
        std::ofstream out("/tmp/generated_adv.cpp");
        out << comp.cppSource();
        out.close();
        int rc = system("g++ -std=c++17 -I engine -I engine/core /tmp/generated_adv.cpp -o /tmp/generated_adv 2>/tmp/gen_adv_err.txt");
        CHECK(rc == 0, "script: all: generated C++ compiles");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail==0?0:1;
}
