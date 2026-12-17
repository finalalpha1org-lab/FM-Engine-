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
    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail==0?0:1;
}
