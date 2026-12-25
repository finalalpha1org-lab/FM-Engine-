// scripting_class_switch_for_test.cpp — Tests for Step 19i:
// Scripting expansion: class/extends, switch statement, for loops.

#include "scripting/Script.h"

#include <cstdio>
#include <string>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while (0)

// Helper: compile script and check it succeeds.
static bool compileScript(const std::string& src, std::string& cppOut) {
    fm::ScriptCompiler compiler;
    bool ok = compiler.compile(src);
    if (ok) cppOut = compiler.cppSource();
    return ok;
}

int main() {
    std::printf("=== Scripting 19i: Class/Extends + Switch + For ===\n");

    // ===== Class definition =====
    std::printf("\n-- Class Definition --\n");
    {
        std::string src = R"(
class Player
then
    func getHealth()
        return 100
    end
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("struct Player") != std::string::npos);
        CHECK(cpp.find("float getHealth()") != std::string::npos);
        CHECK(cpp.find("return 100") != std::string::npos);
    }

    // ===== Class with extends =====
    std::printf("\n-- Class Extends --\n");
    {
        std::string src = R"(
class Character
then
    func getHealth()
        return 50
    end
end

class Player extends Character
then
    func getHealth()
        return 100
    end
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("struct Character") != std::string::npos);
        CHECK(cpp.find("struct Player : public Character") != std::string::npos);
        CHECK(cpp.find("float getHealth()") != std::string::npos);
    }

    // ===== New statement =====
    std::printf("\n-- New Statement --\n");
    {
        std::string src = R"(
class Player
then
    func getHealth()
        return 100
    end
end

new Player as player
set position 0 0 0
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("auto* player = new Player();") != std::string::npos);
        CHECK(cpp.find("player->setPosition") != std::string::npos);
    }

    // ===== New statement without variable =====
    std::printf("\n-- New Statement (anonymous) --\n");
    {
        std::string src = R"(
class Particle
then
end

new Particle
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("new Particle();") != std::string::npos);
    }

    // ===== Switch statement: basic =====
    std::printf("\n-- Switch: Basic --\n");
    {
        std::string src = R"(
set day 2
switch day
then
    case 1:
        print "Monday"
    case 2:
        print "Tuesday"
    default:
        print "Other"
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("switch (static_cast<int>(day))") != std::string::npos);
        CHECK(cpp.find("case 1:") != std::string::npos);
        CHECK(cpp.find("case 2:") != std::string::npos);
        CHECK(cpp.find("default:") != std::string::npos);
        CHECK(cpp.find("break;") != std::string::npos);
    }

    // ===== Switch with expression =====
    std::printf("\n-- Switch: Expression --\n");
    {
        std::string src = R"(
set x 3
set y 2
switch x + y
then
    case 5:
        print "sum is 5"
    default:
        print "other sum"
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("switch (static_cast<int>((x + y)))") != std::string::npos);
        CHECK(cpp.find("case 5:") != std::string::npos);
        CHECK(cpp.find("default:") != std::string::npos);
    }

    // ===== Switch without default =====
    std::printf("\n-- Switch: No Default --\n");
    {
        std::string src = R"(
set n 1
switch n
then
    case 1:
        print "one"
    case 2:
        print "two"
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("switch (static_cast<int>(n))") != std::string::npos);
        CHECK(cpp.find("case 1:") != std::string::npos);
        CHECK(cpp.find("case 2:") != std::string::npos);
        // No default should be present
        CHECK(cpp.find("default:") == std::string::npos);
    }

    // ===== For loop: basic =====
    std::printf("\n-- For Loop: Basic --\n");
    {
        std::string src = R"(
set total 0
for i from 0 to 5
    set total total + i
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("for (float i = 0; i <= 5; ++i)") != std::string::npos);
        CHECK(cpp.find("total = (total + i)") != std::string::npos);
    }

    // ===== For loop with expression bounds =====
    std::printf("\n-- For Loop: Expression Bounds --\n");
    {
        std::string src = R"(
set lo 10
set hi 20
for j from lo to hi
    print j
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("for (float j = lo; j <= hi; ++j)") != std::string::npos);
        CHECK(cpp.find("printf(\"%f\\n\", j)") != std::string::npos);
    }

    // ===== For loop with break =====
    std::printf("\n-- For Loop: With Break --\n");
    {
        std::string src = R"(
for k from 0 to 100
    if k > 5 then
        break
    end
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("for (float k = 0; k <= 100; ++k)") != std::string::npos);
        CHECK(cpp.find("if ((k > 5))") != std::string::npos);
        CHECK(cpp.find("break;") != std::string::npos);
    }

    // ===== For loop with continue =====
    std::printf("\n-- For Loop: With Continue --\n");
    {
        std::string src = R"(
for m from 0 to 10
    if m == 3 then
        continue
    end
    print m
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("for (float m = 0; m <= 10; ++m)") != std::string::npos);
        CHECK(cpp.find("continue;") != std::string::npos);
    }

    // ===== Class with method using for loop =====
    std::printf("\n-- Class: Method with For Loop --\n");
    {
        std::string src = R"(
class Counter
then
    func count()
        set sum 0
        for i from 1 to 4
            set sum sum + i
        end
        return sum
    end
end

new Counter as counter
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("struct Counter") != std::string::npos);
        CHECK(cpp.find("float count()") != std::string::npos);
        CHECK(cpp.find("for (float i = 1; i <= 4; ++i)") != std::string::npos);
        CHECK(cpp.find("auto* counter = new Counter();") != std::string::npos);
    }

    // ===== Class with method using switch =====
    std::printf("\n-- Class: Method with Switch --\n");
    {
        std::string src = R"(
class Handler
then
    func handle(code)
        switch code
        then
            case 1:
                return 10
            case 2:
                return 20
            default:
                return 0
        end
    end
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("struct Handler") != std::string::npos);
        CHECK(cpp.find("float handle(float code)") != std::string::npos);
        CHECK(cpp.find("switch (static_cast<int>(code))") != std::string::npos);
        CHECK(cpp.find("case 1:") != std::string::npos);
        CHECK(cpp.find("case 2:") != std::string::npos);
        CHECK(cpp.find("default:") != std::string::npos);
    }

    // ===== Nested class extends =====
    std::printf("\n-- Class: Multi-level Extends --\n");
    {
        std::string src = R"(
class A
then
    func name()
        return 1
    end
end

class B extends A
then
    func name()
        return 2
    end
end

class C extends B
then
    func name()
        return 3
    end
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("struct A") != std::string::npos);
        CHECK(cpp.find("struct B : public A") != std::string::npos);
        CHECK(cpp.find("struct C : public B") != std::string::npos);
    }

    // ===== Class with multiple methods =====
    std::printf("\n-- Class: Multiple Methods --\n");
    {
        std::string src = R"(
class GameObject
then
    func getPosition()
        return 0
    end
    func getVelocity()
        return 0
    end
    func getRotation()
        return 0
    end
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("float getPosition()") != std::string::npos);
        CHECK(cpp.find("float getVelocity()") != std::string::npos);
        CHECK(cpp.find("float getRotation()") != std::string::npos);
    }

    // ===== Switch with print inside case =====
    std::printf("\n-- Switch: Print in Case --\n");
    {
        std::string src = R"(
set val 42
switch val
then
    case 10:
        print "ten"
    case 42:
        print "forty two"
    case 100:
        print "hundred"
    default:
        print "unknown"
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("case 10:") != std::string::npos);
        CHECK(cpp.find("case 42:") != std::string::npos);
        CHECK(cpp.find("case 100:") != std::string::npos);
        CHECK(cpp.find("printf(\"%s\\n\", \"ten\")") != std::string::npos);
        CHECK(cpp.find("printf(\"%s\\n\", \"forty two\")") != std::string::npos);
    }

    // ===== For loop inside if =====
    std::printf("\n-- For Loop: Inside If --\n");
    {
        std::string src = R"(
set enabled 1
if enabled > 0 then
    for i from 0 to 3
        print i
    end
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("if ((enabled > 0))") != std::string::npos);
        CHECK(cpp.find("for (float i = 0; i <= 3; ++i)") != std::string::npos);
    }

    // ===== Class instantiation in function =====
    std::printf("\n-- New: Inside Function --\n");
    {
        std::string src = R"(
class Item
then
    func getValue()
        return 5
    end
end

func makeItem()
    new Item as item
    return 5
end
)";
        std::string cpp;
        CHECK(compileScript(src, cpp));
        CHECK(cpp.find("float makeItem(float )") != std::string::npos ||
              cpp.find("float makeItem()") != std::string::npos);
        CHECK(cpp.find("auto* item = new Item();") != std::string::npos);

        // FM Script has no `obj method` call syntax. The parser used to drop
        // the trailing `getValue` silently (emitting `return item;`); it is
        // now reported as an error on the right line.
        fm::ScriptCompiler bad;
        CHECK(!bad.compile("func f()\n    new Item as item\n    return item getValue\nend\n"));
        CHECK(!bad.errors().empty() && bad.errors()[0].line == 3 &&
              bad.errors()[0].message.find("getValue") != std::string::npos);
    }

    // ===== Lexer: new keywords are recognized =====
    std::printf("\n-- Lexer: New Keywords --\n");
    {
        fm::Lexer lexer("class Foo extends Bar new switch case default for from to");
        std::vector<fm::Token> tokens = lexer.tokenize();
        bool allKw = true;
        for (const auto& t : tokens) {
            if (t.type == fm::TokenType::Keyword &&
                (t.text == "class" || t.text == "extends" ||
                 t.text == "new" || t.text == "switch" ||
                 t.text == "case" || t.text == "default" ||
                 t.text == "for" || t.text == "from" || t.text == "to")) {
                continue;
            }
            if (t.type == fm::TokenType::Identifier) continue;
            if (t.type == fm::TokenType::Eof) continue;
            allKw = false;
            break;
        }
        CHECK(allKw);
    }

    // ===== Syntax error: class without then =====
    std::printf("\n-- Error: Class Without Then --\n");
    {
        std::string src = R"(
class Player
end
)";
        fm::ScriptCompiler compiler;
        bool ok = compiler.compile(src);
        CHECK(!ok);
    }

    // ===== Syntax error: switch without then =====
    std::printf("\n-- Error: Switch Without Then --\n");
    {
        std::string src = R"(
set x 1
switch x
end
)";
        fm::ScriptCompiler compiler;
        bool ok = compiler.compile(src);
        CHECK(!ok);
    }

    // ===== Syntax error: for without from =====
    std::printf("\n-- Error: For Without From --\n");
    {
        std::string src = R"(
for i to 10
    set x i
end
)";
        fm::ScriptCompiler compiler;
        bool ok = compiler.compile(src);
        CHECK(!ok);
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
