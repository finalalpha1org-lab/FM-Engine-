// FM Flow — macros and shared function/macro libraries
// (docs/FM_FLOW_GAP_MATRIX.md rows 22-23):
//   * Macros: Unreal Blueprint macros / macro libraries, node-blueprint
//     sub-graphs. Inlined at compile time, so they may hold latent nodes and
//     per-instance state; several exec inputs/outputs; locals per instance.
//   * Libraries: Unreal Blueprint Function Libraries, Orchestrator
//     autoloads. Shared by many graphs, private helpers, rename redirects,
//     signature sync, registry-based loading.
#include <scripting/Flow.h>

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace fm;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name)                                                       \
    do {                                                                        \
        if (cond) { ++g_pass; }                                                 \
        else { ++g_fail; std::printf("FAIL: %s (line %d)\n", name, __LINE__); } \
    } while (0)

template <typename T, typename... A>
static int add(FlowGraph& g, A&&... a) { return g.addNode(std::make_unique<T>(std::forward<A>(a)...)); }

static FlowContext quiet() {
    FlowContext c;
    c.echoLog = false;
    return c;
}
static FlowPin pin(const std::string& n, PinType t, float f = 0.0f) {
    FlowPin p;
    p.name = n;
    p.type = t;
    p.floatValue = f;
    p.intValue = static_cast<int>(f);
    return p;
}
static bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
static bool contains(const std::vector<std::string>& v, const std::string& needle) {
    for (const auto& s : v) if (s.find(needle) != std::string::npos) return true;
    return false;
}
static int countType(const FlowGraph& g, const std::string& t) { return static_cast<int>(g.findNodesByType(t).size()); }

// AddTen: exec In -> Out, y = x + 10.
static FlowMacro* makeAddTen(FlowGraph& owner, const std::string& name = "AddTen") {
    FlowMacro* m = owner.addMacro(name, {pin("In", PinType::Exec), pin("x", PinType::Float)},
                                  {pin("Out", PinType::Exec), pin("y", PinType::Float)});
    if (!m) return nullptr;
    FlowGraph& b = m->graph;
    int tin = m->inputsNode(), tout = m->outputsNode();
    int a = b.addNode(std::make_unique<AddNode>());
    b.node(a)->inputs[1].floatValue = 10;
    b.addWire(tin, 1, a, 0);
    b.addWire(a, 0, tout, 1);
    return m;
}
// PlusOne: pure, y = x + 1.
static FlowMacro* makePlusOne(FlowGraph& owner) {
    FlowMacro* m = owner.addMacro("PlusOne", {pin("x", PinType::Float)}, {pin("y", PinType::Float)});
    FlowGraph& b = m->graph;
    int a = b.addNode(std::make_unique<AddNode>());
    b.node(a)->inputs[1].floatValue = 1;
    b.addWire(m->inputsNode(), 0, a, 0);
    b.addWire(a, 0, m->outputsNode(), 0);
    return m;
}
// Event -> instance(exec 0) ; instance exec 0 -> SetVar(var) ; data output `dataOut` -> SetVar value.
static int driveInstance(FlowGraph& g, const std::string& event, int inst, const std::string& var, int dataOut = 1) {
    int ev = add<EventNode>(g, event);
    int sv = add<SetVarNode>(g, var, PinType::Float);
    g.addWire(ev, 0, inst, 0);
    g.addWire(inst, 0, sv, 0);
    if (dataOut >= 0) g.addWire(inst, dataOut, sv, 2);
    return sv;
}

// ============================================================================
static void testMacroBasics() {
    FlowGraph g;
    CHECK(makeAddTen(g) != nullptr, "addMacro");
    CHECK(g.addMacro("AddTen") == nullptr, "duplicate macro name refused");
    CHECK(g.addMacro("Bad", {pin("a", PinType::Float), pin("a", PinType::Int)}) == nullptr, "duplicate pin refused");
    CHECK(g.addMacro("Bad2", {pin("", PinType::Float)}) == nullptr, "empty pin name refused");
    const FlowMacro* m = g.findMacro("AddTen");
    CHECK(m && m->graph.nodeCount() == 3 && m->inputsNode() >= 0 && m->outputsNode() >= 0, "body has tunnels");
    CHECK(m->graph.wireCount() == 3, "first exec in pre-wired to first exec out");

    int inst = g.addMacroInstance("AddTen", Vec2{100, 40});
    CHECK(inst >= 0 && g.node(inst)->inputs.size() == 2 && g.node(inst)->outputs.size() == 2, "instance pins");
    CHECK(g.addMacroInstance("Nope") == -1, "unknown macro instance refused");
    g.node(inst)->inputs[1].floatValue = 5;  // unconnected default
    driveInstance(g, "Start", inst, "r");
    CHECK(g.macroInstanceCount("AddTen") == 1 && g.hasMacroInstances(), "instance count");
    CHECK(g.validate().empty(), "valid graph");

    // Running the source graph directly is an error with a clear message.
    {
        FlowExecutor ex;
        FlowContext ctx = quiet();
        CHECK(!ex.fireEvent(g, ctx, "Start"), "uncompiled macro refuses to run");
        CHECK(ex.lastError().find("compile") != std::string::npos || ctx.error.find("compile") != std::string::npos,
              "error tells the user to compile");
    }

    FlowGraph::MacroExpansion rep;
    auto c = g.compile(&rep);
    CHECK(rep.ok && rep.instancesExpanded == 1 && rep.errors.empty(), "compile ok");
    CHECK(countType(*c, "MacroInstance") == 0 && countType(*c, "MacroInputs") == 0 && countType(*c, "MacroOutputs") == 0,
          "no macro nodes left");
    CHECK(countType(*c, "MacroExecTunnel") == 2 && countType(*c, "MacroDataTunnel") == 2, "tunnels created");
    CHECK(g.hasMacroInstances() && g.nodeCount() == 3, "source graph untouched");
    CHECK(rep.origin.size() == static_cast<std::size_t>(c->nodeCount()), "origin for every node");
    const int addIdx = c->findNodesByType("Add").front();
    CHECK(rep.sourceNodeId(addIdx) == g.node(inst)->id && rep.origin[addIdx].size() == 2 &&
              rep.origin[addIdx][1] == m->graph.node(m->graph.findNodesByType("Add").front())->id,
          "origin maps body copy to instance + body node");
    const int evIdx = c->findNodesByType("Event").front();
    CHECK(rep.origin[evIdx].size() == 1 && c->node(evIdx)->id == g.node(g.findNodesByType("Event").front())->id,
          "outer nodes keep their ids");
    CHECK(near(c->node(addIdx)->position.x, 100.0f) && near(c->node(addIdx)->position.y, 40.0f),
          "body placed at the instance");

    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.fireEvent(*c, ctx, "Start"), "compiled graph runs");
    CHECK(near(ctx.blackboard.getFloat("r"), 15.0f), "macro result 5 + 10");

    // In-place expansion gives the same graph shape.
    FlowGraph h;
    h.fromJson(g.toJson());
    auto r2 = h.expandMacros();
    CHECK(r2.ok && !h.hasMacroInstances() && h.nodeCount() == c->nodeCount(), "expandMacros in place");

    // compileKey changes with macro body edits.
    const unsigned long long k0 = g.compileKey();
    g.findMacro("AddTen")->graph.node(g.findMacro("AddTen")->graph.findNodesByType("Add").front())->inputs[1].floatValue = 20;
    g.findMacro("AddTen")->graph.addNode(std::make_unique<CommentNode>());
    CHECK(g.compileKey() != k0, "compileKey tracks macro bodies");
}

// Every use of a macro data input re-evaluates it (Unreal semantics).
static void testDataReevaluation() {
    FlowGraph g;
    FlowMacro* m = g.addMacro("BumpAndSee", {pin("In", PinType::Exec), pin("x", PinType::Float)},
                              {pin("Out", PinType::Exec)});
    {
        FlowGraph& b = m->graph;
        int tin = m->inputsNode(), tout = m->outputsNode();
        b.removeWire(tin, 0, tout, 0);
        int a = b.addNode(std::make_unique<AddNode>());
        b.node(a)->inputs[1].floatValue = 1;
        int s1 = b.addNode(std::make_unique<SetVarNode>("counter", PinType::Float));
        int s2 = b.addNode(std::make_unique<SetVarNode>("seen", PinType::Float));
        b.addWire(tin, 1, a, 0);
        b.addWire(a, 0, s1, 2);
        b.addWire(tin, 1, s2, 2);
        b.addWire(tin, 0, s1, 0);
        b.addWire(s1, 0, s2, 0);
        b.addWire(s2, 0, tout, 0);
    }
    int inst = g.addMacroInstance("BumpAndSee");
    int get = add<GetVarNode>(g, "counter", PinType::Float);
    g.addWire(get, 0, inst, 1);
    driveInstance(g, "Start", inst, "after", -1);
    auto c = g.compile();
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.fireEvent(*c, ctx, "Start"), "run");
    CHECK(near(ctx.blackboard.getFloat("counter"), 1.0f), "counter bumped");
    CHECK(near(ctx.blackboard.getFloat("seen"), 1.0f), "second use of x sees the new counter (re-evaluated)");
}

// Macros may contain latent nodes; each instance waits on its own.
static void testLatentAndPerInstanceState() {
    FlowGraph g;
    FlowMacro* m = g.addMacro("WaitThen", {pin("In", PinType::Exec), pin("d", PinType::Float, 1.0f)},
                              {pin("Out", PinType::Exec)});
    {
        FlowGraph& b = m->graph;
        int tin = m->inputsNode(), tout = m->outputsNode();
        b.removeWire(tin, 0, tout, 0);
        int d = b.addNode(std::make_unique<ExecDelayNode>());
        b.addWire(tin, 0, d, 0);
        b.addWire(tin, 1, d, 1);
        b.addWire(d, 0, tout, 0);
    }
    CHECK(g.validate().empty(), "latent macro is valid in an event graph");
    int ev = add<EventNode>(g, "Start");
    int seq = add<ExecSequenceNode>(g, 2);
    int a = g.addMacroInstance("WaitThen");
    int b = g.addMacroInstance("WaitThen");
    g.node(a)->inputs[1].floatValue = 1.0f;
    g.node(b)->inputs[1].floatValue = 2.0f;
    int sa = add<SetVarNode>(g, "a", PinType::Float);
    int sb = add<SetVarNode>(g, "b", PinType::Float);
    g.node(sa)->inputs[2].floatValue = 1;
    g.node(sb)->inputs[2].floatValue = 1;
    g.addWire(ev, 0, seq, 0);
    g.addWire(seq, 0, a, 0);
    g.addWire(seq, 1, b, 0);
    g.addWire(a, 0, sa, 0);
    g.addWire(b, 0, sb, 0);
    auto c = g.compile();
    CHECK(countType(*c, "ExecDelay") == 2, "each instance has its own Delay");
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.fireEvent(*c, ctx, "Start"), "start");
    CHECK(ex.pendingLatentCount() == 2 && !ctx.blackboard.has("a"), "both waiting");
    ex.tick(*c, ctx, 1.1f);
    CHECK(near(ctx.blackboard.getFloat("a"), 1.0f) && !ctx.blackboard.has("b"), "first instance done after 1s");
    ex.tick(*c, ctx, 1.0f);
    CHECK(near(ctx.blackboard.getFloat("b"), 1.0f) && ex.pendingLatentCount() == 0, "second instance after 2s");

    // DoOnce inside a macro: one gate per instance.
    FlowGraph o;
    FlowMacro* once = o.addMacro("Once", {pin("In", PinType::Exec)}, {pin("Out", PinType::Exec)});
    {
        FlowGraph& bb = once->graph;
        int tin = once->inputsNode(), tout = once->outputsNode();
        bb.removeWire(tin, 0, tout, 0);
        int d = bb.addNode(std::make_unique<ExecDoOnceNode>());
        bb.addWire(tin, 0, d, 0);
        bb.addWire(d, 0, tout, 0);
    }
    auto counter = [&](const std::string& event, const std::string& var) {
        int ev2 = add<EventNode>(o, event);
        int inst = o.addMacroInstance("Once");
        int get = add<GetVarNode>(o, var, PinType::Float);
        int inc = add<AddNode>(o);
        o.node(inc)->inputs[1].floatValue = 1;
        int sv = add<SetVarNode>(o, var, PinType::Float);
        o.addWire(get, 0, inc, 0);
        o.addWire(inc, 0, sv, 2);
        o.addWire(ev2, 0, inst, 0);
        o.addWire(inst, 0, sv, 0);
    };
    counter("A", "ca");
    counter("B", "cb");
    auto oc = o.compile();
    FlowExecutor ex2;
    FlowContext c2 = quiet();
    ex2.fireEvent(*oc, c2, "A");
    ex2.fireEvent(*oc, c2, "A");
    ex2.fireEvent(*oc, c2, "B");
    CHECK(near(c2.blackboard.getFloat("ca"), 1.0f) && near(c2.blackboard.getFloat("cb"), 1.0f),
          "per-instance DoOnce state");
}

// Several exec inputs/outputs; input k is routed by the tunnel.
static void testMultiExec() {
    FlowGraph g;
    FlowMacro* m = g.addMacro("Cross", {pin("A", PinType::Exec), pin("B", PinType::Exec)},
                              {pin("OutA", PinType::Exec), pin("OutB", PinType::Exec)});
    {
        FlowGraph& b = m->graph;
        int tin = m->inputsNode(), tout = m->outputsNode();
        b.removeWire(tin, 0, tout, 0);
        b.addWire(tin, 0, tout, 1);  // A -> OutB
        b.addWire(tin, 1, tout, 0);  // B -> OutA
    }
    int inst = g.addMacroInstance("Cross");
    int ea = add<EventNode>(g, "EA");
    int eb = add<EventNode>(g, "EB");
    int sa = add<SetVarNode>(g, "hitA", PinType::Float);
    int sb = add<SetVarNode>(g, "hitB", PinType::Float);
    g.node(sa)->inputs[2].floatValue = 1;
    g.node(sb)->inputs[2].floatValue = 1;
    g.addWire(ea, 0, inst, 0);
    g.addWire(eb, 0, inst, 1);
    g.addWire(inst, 0, sa, 0);
    g.addWire(inst, 1, sb, 0);
    auto c = g.compile();
    FlowExecutor ex;
    FlowContext ctx = quiet();
    ex.fireEvent(*c, ctx, "EA");
    CHECK(ctx.blackboard.has("hitB") && !ctx.blackboard.has("hitA"), "exec A routed to OutB");
    FlowContext ctx2 = quiet();
    ex.fireEvent(*c, ctx2, "EB");
    CHECK(ctx2.blackboard.has("hitA") && !ctx2.blackboard.has("hitB"), "exec B routed to OutA");
}

static void testNestedRecursiveAndLocals() {
    FlowGraph g;
    makePlusOne(g);
    FlowMacro* two = g.addMacro("PlusTwo", {pin("x", PinType::Float)}, {pin("y", PinType::Float)});
    {
        FlowGraph& b = two->graph;
        // Macro bodies can use other macros of the same owner.
        auto inst = [&]() { return g.addMacroInstanceIn(b, "PlusOne"); };
        int p1 = inst(), p2 = inst();
        b.addWire(two->inputsNode(), 0, p1, 0);
        b.addWire(p1, 0, p2, 0);
        b.addWire(p2, 0, two->outputsNode(), 0);
    }
    int i2 = g.addMacroInstance("PlusTwo");
    g.node(i2)->inputs[0].floatValue = 3;
    int ev = add<EventNode>(g, "Start");
    int sv = add<SetVarNode>(g, "r", PinType::Float);
    g.addWire(ev, 0, sv, 0);
    g.addWire(i2, 0, sv, 2);
    CHECK(g.validate().empty(), "nested macros valid");
    FlowGraph::MacroExpansion rep;
    auto c = g.compile(&rep);
    CHECK(rep.ok && rep.instancesExpanded == 3, "three instances expanded (1 + 2 nested)");
    bool deep = false;
    for (const auto& o : rep.origin) deep = deep || o.size() == 3;
    CHECK(deep, "nested origin chain instance > instance > node");
    FlowExecutor ex;
    FlowContext ctx = quiet();
    ex.fireEvent(*c, ctx, "Start");
    CHECK(near(ctx.blackboard.getFloat("r"), 5.0f), "pure nested macro 3 + 1 + 1");

    // Recursion is refused.
    FlowGraph r;
    FlowMacro* loop = r.addMacro("Loop", {pin("In", PinType::Exec)}, {pin("Out", PinType::Exec)});
    CHECK(r.addMacroInstanceIn(loop->graph, "Loop") >= 0, "instance inside a macro body");
    r.addMacroInstance("Loop");
    CHECK(contains(r.validateMacros(), "recursive"), "validate flags recursion");
    FlowGraph::MacroExpansion rr;
    auto rc = r.compile(&rr);
    CHECK(!rr.ok && contains(rr.errors, "itself") && !rc->hasMacroInstances(), "expansion stops on recursion");

    // Per-instance locals.
    FlowGraph l;
    FlowMacro* cnt = l.addMacro("Count", {pin("In", PinType::Exec)}, {pin("Out", PinType::Exec), pin("n", PinType::Float)});
    cnt->declareLocal("n", pin("n", PinType::Float, 10));
    {
        FlowGraph& b = cnt->graph;
        int tin = cnt->inputsNode(), tout = cnt->outputsNode();
        b.removeWire(tin, 0, tout, 0);
        int get = b.addNode(std::make_unique<GetVarNode>("n", PinType::Float));
        int inc = b.addNode(std::make_unique<AddNode>());
        b.node(inc)->inputs[1].floatValue = 1;
        int set = b.addNode(std::make_unique<SetVarNode>("n", PinType::Float));
        b.addWire(get, 0, inc, 0);
        b.addWire(inc, 0, set, 2);
        b.addWire(tin, 0, set, 0);
        b.addWire(set, 0, tout, 0);
        b.addWire(set, 1, tout, 1);
    }
    int ia = l.addMacroInstance("Count");
    int ib = l.addMacroInstance("Count");
    driveInstance(l, "A", ia, "outA");
    driveInstance(l, "B", ib, "outB");
    auto lc = l.compile();
    FlowExecutor lex;
    FlowContext lctx = quiet();
    lc->applyVariableDefaults(lctx.blackboard);
    lex.fireEvent(*lc, lctx, "A");
    lex.fireEvent(*lc, lctx, "A");
    lex.fireEvent(*lc, lctx, "B");
    CHECK(near(lctx.blackboard.getFloat("outA"), 12.0f), "instance A local counted 10 -> 12");
    CHECK(near(lctx.blackboard.getFloat("outB"), 11.0f), "instance B has its own local");
    CHECK(!lctx.blackboard.has("n"), "local does not leak into the graph namespace");
}

static void testSplitPinsAndSignature() {
    FlowGraph g;
    FlowMacro* m = g.addMacro("Len", {pin("v", PinType::Vec3)}, {pin("len", PinType::Float)});
    {
        FlowGraph& b = m->graph;
        int len = b.addNode(std::make_unique<LengthVectorNode>());
        b.addWire(m->inputsNode(), 0, len, 0);
        b.addWire(len, 0, m->outputsNode(), 0);
    }
    int inst = g.addMacroInstance("Len");
    CHECK(g.splitPin(inst, 0, true), "split the instance's Vec3 input");
    int x = add<GetVarNode>(g, "x", PinType::Float);
    CHECK(g.addComponentWire(x, 0, -1, inst, 0, 0), "float into v.x");
    g.setComponentDefault(inst, 0, 1, 4.0f);
    int ev = add<EventNode>(g, "Start");
    int sv = add<SetVarNode>(g, "len", PinType::Float);
    g.addWire(ev, 0, sv, 0);
    g.addWire(inst, 0, sv, 2);
    auto c = g.compile();
    FlowExecutor ex;
    FlowContext ctx = quiet();
    ctx.blackboard.setFloat("x", 3.0f);
    CHECK(ex.fireEvent(*c, ctx, "Start"), "run split");
    CHECK(near(ctx.blackboard.getFloat("len"), 5.0f), "split component wire + sub-pin default through the macro");

    // Signature change: instances and tunnels reconstructed, wires kept.
    auto rep = g.setMacroSignature("Len", {pin("v", PinType::Vec3), pin("scale", PinType::Float, 2.0f)},
                                   {pin("len", PinType::Float)});
    CHECK(rep.ok && g.node(inst)->inputs.size() == 2, "instance gained a pin");
    bool kept = false;
    for (const auto& w : g.wires()) kept = kept || (w.sourceNode == inst && w.targetNode == sv);
    CHECK(kept && g.validate().empty(), "wires kept, graph valid");
    CHECK(g.findMacro("Len")->graph.node(g.findMacro("Len")->inputsNode())->outputs.size() == 2, "Inputs tunnel rebuilt");
    CHECK(!g.setMacroSignature("Len", {pin("v", PinType::None)}, {}).ok, "invalid signature refused");

    // Rename + remove.
    CHECK(g.renameMacro("Len", "Length") && g.node(inst)->label == "Length" && g.macroInstanceCount("Length") == 1,
          "rename updates instances");
    CHECK(g.validate().empty(), "valid after rename");
    CHECK(g.removeMacro("Length") && g.findNodesByType("MacroInstance").empty(), "remove deletes instances");
    CHECK(!g.removeMacro("Length"), "remove twice");

    // Out-of-date instance is refreshed during expansion.
    FlowGraph s;
    makeAddTen(s);
    int si = s.addMacroInstance("AddTen");
    s.findMacro("AddTen")->outputs.push_back(pin("extra", PinType::Float));  // behind the graph's back
    CHECK(contains(s.validateMacros(), "out of date"), "validate flags stale instance");
    FlowGraph::MacroExpansion er;
    s.compile(&er);
    CHECK(contains(er.messages, "refreshed"), "expansion refreshes stale instance");
    (void)si;
}

static void testSerializeAndFunctions() {
    FlowGraph g;
    makeAddTen(g)->description = "adds ten";
    g.findMacro("AddTen")->category = "Math";
    int inst = g.addMacroInstance("AddTen");
    g.node(inst)->inputs[1].floatValue = 1;
    driveInstance(g, "Start", inst, "r");
    const std::string text = g.serialize();
    CHECK(text.find("\"version\":4") != std::string::npos && text.find("\"macros\"") != std::string::npos,
          "format 4 with macros");
    FlowGraph h;
    CHECK(h.deserialize(text) && h.findMacro("AddTen") && h.findMacro("AddTen")->description == "adds ten" &&
              h.findMacro("AddTen")->category == "Math",
          "macro round trip");
    auto c = h.compile();
    FlowExecutor ex;
    FlowContext ctx = quiet();
    ex.fireEvent(*c, ctx, "Start");
    CHECK(near(ctx.blackboard.getFloat("r"), 11.0f), "loaded macro runs");
    FlowGraph plain;
    add<AddNode>(plain);
    CHECK(plain.serialize().find("\"version\":2") != std::string::npos, "plain graph still version 2");
    FlowGraph evil;
    CHECK(evil.deserialize(R"({"version":4,"nodes":[],"wires":[],"macros":[{"name":"M","inputs":[{"name":"a","type":"float"},{"name":"a","type":"float"}],"outputs":[],"graph":{"nodes":[],"wires":[]}}]})") &&
              evil.macros().empty(),
          "invalid macro signature in a document is dropped");

    // A function body using a (pure) macro: expanded when the frame is built.
    FlowGraph f;
    makePlusOne(f);
    FlowFunction* fn = f.addFunction("Inc2", {pin("x", PinType::Float)}, {pin("y", PinType::Float)});
    {
        FlowGraph& b = fn->graph;
        auto inst2 = [&]() { return f.addMacroInstanceIn(b, "PlusOne"); };
        int entry = fn->entryNode(), res = fn->resultNodes()[0];
        int p1 = inst2(), p2 = inst2();
        b.addWire(entry, 1, p1, 0);
        b.addWire(p1, 0, p2, 0);
        b.addWire(p2, 0, res, 1);
    }
    int call = f.addFunctionCall("Inc2");
    f.node(call)->inputs[1].floatValue = 40;
    int fev = add<EventNode>(f, "Start");
    int fsv = add<SetVarNode>(f, "r", PinType::Float);
    f.addWire(fev, 0, call, 0);
    f.addWire(call, 0, fsv, 0);
    f.addWire(call, 1, fsv, 2);
    CHECK(f.validate().empty(), "function using a macro is valid");
    FlowContext fctx = quiet();
    CHECK(ex.fireEvent(f, fctx, "Start"), "function frame expands its macros");
    CHECK(near(fctx.blackboard.getFloat("r"), 42.0f), "40 + 1 + 1 inside a function");
    fctx = quiet();
    f.node(call)->inputs[1].floatValue = 1;
    ex.fireEvent(f, fctx, "Start");
    CHECK(near(fctx.blackboard.getFloat("r"), 3.0f), "frame reused, new argument");
    // Edit the macro body: the cached frame is rebuilt.
    {
        FlowMacro* p = f.findMacro("PlusOne");
        p->graph.node(p->graph.findNodesByType("Add").front())->inputs[1].floatValue = 5;
        p->graph.addNode(std::make_unique<CommentNode>());
    }
    fctx = quiet();
    ex.fireEvent(f, fctx, "Start");
    CHECK(near(fctx.blackboard.getFloat("r"), 11.0f), "macro edit reaches the function frame");

    // A latent macro is not allowed inside a function.
    FlowGraph lf;
    FlowMacro* w = lf.addMacro("Wait", {pin("In", PinType::Exec)}, {pin("Out", PinType::Exec)});
    {
        FlowGraph& b = w->graph;
        b.removeWire(w->inputsNode(), 0, w->outputsNode(), 0);
        int d = b.addNode(std::make_unique<ExecDelayNode>());
        b.addWire(w->inputsNode(), 0, d, 0);
        b.addWire(d, 0, w->outputsNode(), 0);
    }
    FlowFunction* wf = lf.addFunction("Slow");
    {
        FlowGraph& b = wf->graph;
        int entry = wf->entryNode(), res = wf->resultNodes()[0];
        b.removeWire(entry, 0, res, 0);
        int wi = lf.addMacroInstanceIn(b, "Wait");
        b.addWire(entry, 0, wi, 0);
        b.addWire(wi, 0, res, 0);
    }
    CHECK(contains(lf.validateMacros(), "latent"), "latent macro in a function is flagged");
    int lc = lf.addFunctionCall("Slow");
    int lev = add<EventNode>(lf, "Start");
    lf.addWire(lev, 0, lc, 0);
    FlowContext lctx = quiet();
    FlowExecutor lex;
    lf.findMacro("Wait")->graph.node(lf.findMacro("Wait")->graph.findNodesByType("ExecDelay").front())->inputs[1].floatValue = 1;
    CHECK(!lex.fireEvent(lf, lctx, "Start"), "running it fails like any latent node in a function");
}

// ============================================================================
// Libraries
// ============================================================================
// MathLib: Square(x) = Mul(x, x) with Mul private; macro Twice (exec twice).
static std::shared_ptr<FlowLibrary> makeMathLib() {
    auto lib = std::make_shared<FlowLibrary>("MathLib");
    lib->description = "shared math";
    FlowFunction* mul = lib->addFunction("Mul", {pin("a", PinType::Float), pin("b", PinType::Float)},
                                         {pin("r", PinType::Float)}, true);
    mul->isPrivate = true;
    {
        FlowGraph& b = mul->graph;
        int entry = mul->entryNode(), res = mul->resultNodes()[0];
        int m = b.addNode(std::make_unique<MultiplyNode>());
        b.addWire(entry, 1, m, 0);
        b.addWire(entry, 2, m, 1);
        b.addWire(m, 0, res, 1);
    }
    FlowFunction* sq = lib->addFunction("Square", {pin("x", PinType::Float)}, {pin("y", PinType::Float)});
    {
        FlowGraph& b = sq->graph;
        int entry = sq->entryNode(), res = sq->resultNodes()[0];
        int call = lib->graph().addFunctionCallIn(b, "Mul");  // private helper: visible inside the library
        b.addWire(entry, 1, call, 0);
        b.addWire(entry, 1, call, 1);
        b.addWire(call, 0, res, 1);
    }
    // Library macro using the private helper (bound on expansion).
    FlowMacro* tw = lib->addMacro("Cube", {pin("x", PinType::Float)}, {pin("y", PinType::Float)});
    {
        FlowGraph& b = tw->graph;
        int c1 = lib->graph().addFunctionCallIn(b, "Mul");
        int c2 = lib->graph().addFunctionCallIn(b, "Mul");
        b.addWire(tw->inputsNode(), 0, c1, 0);
        b.addWire(tw->inputsNode(), 0, c1, 1);
        b.addWire(c1, 0, c2, 0);
        b.addWire(tw->inputsNode(), 0, c2, 1);
        b.addWire(c2, 0, tw->outputsNode(), 0);
    }
    return lib;
}

static int squareUser(FlowGraph& g, float x, const std::string& var) {
    int call = g.addFunctionCall("Square");
    if (call < 0) return -1;
    g.node(call)->inputs[1].floatValue = x;
    int ev = add<EventNode>(g, "Start");
    int sv = add<SetVarNode>(g, var, PinType::Float);
    g.addWire(ev, 0, call, 0);
    g.addWire(call, 0, sv, 0);
    g.addWire(call, 1, sv, 2);
    return call;
}

static void testLibraryBasics() {
    auto lib = makeMathLib();
    CHECK(lib->validate().empty(), "library valid");
    FlowGraph a, b;
    CHECK(a.addLibrary(lib) && b.addLibrary(lib), "two graphs share one library");
    CHECK(!a.addLibrary(lib), "attach twice refused");
    CHECK(!lib->graph().addLibrary(lib), "library cannot attach itself");
    int ca = squareUser(a, 3, "r");
    int cb = squareUser(b, 4, "r");
    CHECK(ca >= 0 && cb >= 0, "call nodes for a library function");
    CHECK(flow_fn_detail::libraryOf(*a.node(ca)) == "MathLib", "library call is bound to its library");
    CHECK(a.addFunctionCall("Mul") == -1, "private library function hidden from users");
    CHECK(a.validate().empty(), "user graph valid");
    FlowExecutor ex;
    FlowContext x = quiet(), y = quiet();
    CHECK(ex.fireEvent(a, x, "Start") && ex.fireEvent(b, y, "Start"), "both graphs run");
    CHECK(near(x.blackboard.getFloat("r"), 9.0f) && near(y.blackboard.getFloat("r"), 16.0f),
          "library function (with private helper) in both graphs");
    CHECK(lib->graph().findFunction("Square")->callCount >= 2, "one shared definition");

    // Library bodies run in the LIBRARY scope: a user function with the
    // same name as the private helper is not used.
    FlowFunction* fake = a.addFunction("Mul", {pin("a", PinType::Float), pin("b", PinType::Float)},
                                       {pin("r", PinType::Float)}, true);
    (void)fake;  // returns the default 0
    x = quiet();
    ex.fireEvent(a, x, "Start");
    CHECK(near(x.blackboard.getFloat("r"), 9.0f), "library body ignores the caller's functions");
    // A local function named like the library one does not hijack the bound call.
    a.addFunction("Square", {pin("x", PinType::Float)}, {pin("y", PinType::Float)});
    x = quiet();
    ex.fireEvent(a, x, "Start");
    CHECK(near(x.blackboard.getFloat("r"), 9.0f), "bound library call unaffected by a local 'Square'");
    a.removeFunction("Square", false);
    a.removeFunction("Mul", false);

    // Explicit binding to a private function is an authoring error.
    FlowGraph p;
    p.addLibrary(lib);
    {
        auto n = std::make_unique<CallFunctionNode>("Mul");
        n->params = flow_fn_detail::functionParams("Mul", "MathLib");
        std::vector<FlowPin> ins, outs;
        n->allocatePins(p, ins, outs);
        n->inputs = ins;
        n->outputs = outs;
        p.addNode(std::move(n));
    }
    CHECK(contains(p.validate(), "private"), "validate flags a private binding");

    // Library macro: expanded into the user graph; its body still reaches
    // the library's private helper.
    FlowGraph m;
    m.addLibrary(lib);
    int inst = m.addMacroInstance("Cube");
    CHECK(inst >= 0 && flow_fn_detail::libraryOf(*m.node(inst)) == "MathLib", "library macro instance");
    m.node(inst)->inputs[0].floatValue = 2;
    int ev = add<EventNode>(m, "Start");
    int sv = add<SetVarNode>(m, "c", PinType::Float);
    m.addWire(ev, 0, sv, 0);
    m.addWire(inst, 0, sv, 2);
    CHECK(m.validate().empty(), "graph with library macro valid");
    FlowGraph::MacroExpansion rep;
    auto c = m.compile(&rep);
    CHECK(rep.ok, "library macro expands");
    bool bound = true;
    for (int i : c->findNodesByType("CallFunction")) bound = bound && flow_fn_detail::libraryOf(*c->node(i)) == "MathLib";
    CHECK(bound, "calls copied from the library macro are bound to the library");
    FlowContext mc = quiet();
    CHECK(ex.fireEvent(*c, mc, "Start"), "run library macro");
    CHECK(near(mc.blackboard.getFloat("c"), 8.0f), "Cube(2) = 8 via private Mul");

    CHECK(a.removeLibrary("MathLib") && contains(a.validate(), "unknown function 'Square'"),
          "detached library -> unknown function reported");
}

static void testLibraryEvolution() {
    auto lib = makeMathLib();
    FlowGraph g;
    g.addLibrary(lib);
    int call = squareUser(g, 5, "r");
    // Signature change in the library: user graph syncs, wires survive.
    auto rep = lib->graph().setFunctionSignature("Square", {pin("x", PinType::Float), pin("bias", PinType::Float)},
                                                 {pin("y", PinType::Float)});
    CHECK(rep.ok, "library signature change");
    CHECK(g.node(call)->inputs.size() == 2, "user call not changed before sync");
    CHECK(g.syncLibraries() == 1 && g.node(call)->inputs.size() == 3, "syncLibraries reconstructs the call");
    bool kept = false;
    for (const auto& w : g.wires()) kept = kept || (w.sourceNode == call && w.sourcePin == 1);
    CHECK(kept, "return wire kept by name");
    CHECK(g.syncLibraries() == 0, "second sync is a no-op");

    // Rename in the library leaves a redirect.
    CHECK(lib->graph().renameFunction("Square", "Sq"), "rename in library");
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.fireEvent(g, ctx, "Start") && near(ctx.blackboard.getFloat("r"), 25.0f),
          "old call follows the redirect before sync");
    g.syncLibraries();
    CHECK(flow_fn_detail::functionOf(*g.node(call)) == "Sq" && g.node(call)->label == "Sq", "sync rewrites the name");
    CHECK(lib->graph().renameFunction("Sq", "Square") && lib->graph().resolveFunction("Sq").name == "Square",
          "redirect chain follows renames back");
    ctx = quiet();
    CHECK(ex.fireEvent(g, ctx, "Start") && near(ctx.blackboard.getFloat("r"), 25.0f), "still runs after rename back");

    // Library document round trip (keeps redirects).
    const std::string text = lib->serialize();
    FlowLibrary copy;
    CHECK(copy.deserialize(text) && copy.name() == "MathLib" && copy.description == "shared math" &&
              copy.graph().findFunction("Square") && copy.graph().findFunction("Mul")->isPrivate &&
              copy.graph().findMacro("Cube"),
          "library round trip");
    CHECK(copy.graph().resolveFunction("Sq").fn != nullptr, "redirects saved");
    CHECK(!copy.deserialize(R"({"flowLibrary":2,"name":"X","graph":{"nodes":[],"wires":[]}})") &&
              copy.name() == "MathLib",
          "newer library format refused, library intact");
    CHECK(!copy.deserialize(R"({"version":2,"nodes":[],"wires":[]})"), "plain graph is not a library");
}

static void testRegistryAndLoading() {
    FlowLibraryRegistry::clear();
    auto lib = makeMathLib();
    FlowGraph g;
    g.addLibrary(lib);
    squareUser(g, 6, "r");
    const std::string text = g.serialize();
    CHECK(text.find("\"libraries\":[\"MathLib\"]") != std::string::npos, "library saved by name");

    FlowGraph missing;
    CHECK(missing.deserialize(text), "loads without the library");
    CHECK(missing.missingLibraries().size() == 1 && contains(missing.validate(), "not registered"),
          "missing library reported");
    CHECK(missing.serialize().find("\"libraries\":[\"MathLib\"]") != std::string::npos, "missing name kept on save");

    FlowLibraryRegistry::add(lib);
    CHECK(missing.relinkLibraries() == 1 && missing.missingLibraries().empty() && missing.findLibrary("MathLib"),
          "relink after registering");
    FlowGraph loaded;
    CHECK(loaded.deserialize(text) && loaded.findLibrary("MathLib") == lib.get(), "registry resolves on load");
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.fireEvent(loaded, ctx, "Start") && near(ctx.blackboard.getFloat("r"), 36.0f), "loaded graph runs");

    // compile() keeps the same library objects.
    auto c = loaded.compile();
    CHECK(c->findLibrary("MathLib") == lib.get(), "compiled graph shares the library");

    // Library chains: a library using another library, and cycles.
    auto base = std::make_shared<FlowLibrary>("Base");
    FlowFunction* two = base->addFunction("Two", {}, {pin("v", PinType::Float, 2.0f)}, true);
    {
        FlowGraph& b = two->graph;
        b.node(two->resultNodes()[0])->inputs[1].floatValue = 2;
    }
    auto top = std::make_shared<FlowLibrary>("Top");
    CHECK(top->graph().addLibrary(base), "library attaches library");
    FlowFunction* four = top->addFunction("Four", {}, {pin("v", PinType::Float)}, true);
    {
        FlowGraph& b = four->graph;
        int c1 = top->graph().addFunctionCallIn(b, "Two");
        int c2 = top->graph().addFunctionCallIn(b, "Two");
        int s = b.addNode(std::make_unique<AddNode>());
        b.addWire(c1, 0, s, 0);
        b.addWire(c2, 0, s, 1);
        b.addWire(s, 0, four->resultNodes()[0], 1);
    }
    CHECK(flow_fn_detail::libraryOf(*four->graph.node(four->graph.findNodesByType("CallFunction").front())) == "Base",
          "call into Base bound");
    CHECK(base->graph().addLibrary(top), "cycle Top <-> Base allowed");
    FlowGraph u;
    u.addLibrary(top);
    int fc = u.addFunctionCall("Four");
    int ev = add<EventNode>(u, "Start");
    int sv = add<SetVarNode>(u, "v", PinType::Float);
    u.addWire(ev, 0, sv, 0);
    u.addWire(fc, 0, sv, 2);
    CHECK(u.findLibrary("Base") == base.get(), "transitive library lookup");
    CHECK(u.compileKey() != 0, "compileKey terminates on library cycles");
    CHECK(u.validate().empty(), "chained libraries valid");
    ctx = quiet();
    CHECK(ex.fireEvent(u, ctx, "Start") && near(ctx.blackboard.getFloat("v"), 4.0f), "Four = Two + Two across libraries");
    base->graph().removeLibrary("Top");  // break the shared_ptr cycle
    FlowLibraryRegistry::clear();
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testMacroBasics();
    testDataReevaluation();
    testLatentAndPerInstanceState();
    testMultiExec();
    testNestedRecursiveAndLocals();
    testSplitPinsAndSignature();
    testSerializeAndFunctions();
    testLibraryBasics();
    testLibraryEvolution();
    testRegistryAndLoading();
    std::printf("flow_macros_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
