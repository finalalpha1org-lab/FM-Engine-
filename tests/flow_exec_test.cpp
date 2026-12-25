// FM Flow execution-pin tests — the flow-stack model ported from Godot
// VisualScript (VisualScriptInstance::_call_internal), plus wire-validation
// and deserialize-hardening fixes in engine/scripting/Flow.h.
#include <scripting/Flow.h>

#include <cstdio>
#include <string>
#include <vector>

using namespace fm;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name)                                         \
    do {                                                          \
        if (cond) { ++g_pass; }                                   \
        else { ++g_fail; std::printf("FAIL: %s (line %d)\n", name, __LINE__); } \
    } while (0)

template <typename T>
static int add(FlowGraph& g) { return g.addNode(std::make_unique<T>()); }

static int addPrint(FlowGraph& g, const std::string& msg) {
    int i = add<ExecPrintNode>(g);
    g.node(i)->inputs[1].stringValue = msg;
    return i;
}

static std::string joined(const std::vector<std::string>& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + v[i];
    return s;
}

static FlowContext quietCtx() {
    FlowContext ctx;
    ctx.echoLog = false;
    return ctx;
}

// Event -> Print A -> Print B
static void testLinearChain() {
    FlowGraph g;
    int ev = g.addNode(std::make_unique<EventNode>("Start"));
    int a = addPrint(g, "A"), b = addPrint(g, "B");
    g.addWire(ev, 0, a, 0);
    g.addWire(a, 0, b, 0);
    FlowExecutor ex;
    auto ctx = quietCtx();
    int fired = 0;
    CHECK(ex.fireEvent(g, ctx, "Start", &fired), "linear: runs");
    CHECK(fired == 1, "linear: one event fired");
    CHECK(joined(ctx.log) == "A,B", "linear: order A,B");
    ctx.log.clear();
    CHECK(ex.fireEvent(g, ctx, "Tick", &fired) && fired == 0, "linear: other event not fired");
    CHECK(ctx.log.empty(), "linear: nothing printed for Tick");
}

// Branch: true/false choose the path, done runs after the taken path.
static void testBranch() {
    for (int cond = 0; cond < 2; ++cond) {
        FlowGraph g;
        int ev = add<EventNode>(g);
        int br = add<ExecBranchNode>(g);
        g.node(br)->inputs[1].boolValue = cond != 0;
        int t = addPrint(g, "T"), t2 = addPrint(g, "T2"), f = addPrint(g, "F"), d = addPrint(g, "D");
        g.addWire(ev, 0, br, 0);
        g.addWire(br, 0, t, 0);
        g.addWire(t, 0, t2, 0);
        g.addWire(br, 1, f, 0);
        g.addWire(br, 2, d, 0);
        FlowExecutor ex;
        auto ctx = quietCtx();
        CHECK(ex.runFrom(g, ctx, ev), "branch: runs");
        CHECK(joined(ctx.log) == (cond ? "T,T2,D" : "F,D"), cond ? "branch: true path then done" : "branch: false path then done");
    }
}

// Sequence: then0 (whole chain) before then1 before then2.
static void testSequence() {
    FlowGraph g;
    int ev = add<EventNode>(g);
    int sq = add<ExecSequenceNode>(g);
    int a = addPrint(g, "A"), a2 = addPrint(g, "A2"), b = addPrint(g, "B"), c = addPrint(g, "C");
    g.addWire(ev, 0, sq, 0);
    g.addWire(sq, 0, a, 0);
    g.addWire(a, 0, a2, 0);
    g.addWire(sq, 1, b, 0);
    g.addWire(sq, 2, c, 0);
    FlowExecutor ex;
    auto ctx = quietCtx();
    CHECK(ex.runFrom(g, ctx, ev), "sequence: runs");
    CHECK(joined(ctx.log) == "A,A2,B,C", "sequence: A,A2,B,C");
    ctx.log.clear();
    CHECK(ex.runFrom(g, ctx, ev) && joined(ctx.log) == "A,A2,B,C", "sequence: restarts on second run");

    // Unwired middle output is skipped.
    FlowGraph g2;
    int ev2 = add<EventNode>(g2);
    int sq2 = g2.addNode(std::make_unique<ExecSequenceNode>(4));
    int x = addPrint(g2, "X"), z = addPrint(g2, "Z");
    g2.addWire(ev2, 0, sq2, 0);
    g2.addWire(sq2, 0, x, 0);
    g2.addWire(sq2, 3, z, 0);
    auto ctx2 = quietCtx();
    CHECK(ex.runFrom(g2, ctx2, ev2) && joined(ctx2.log) == "X,Z", "sequence: 4 outputs, gaps skipped");
}

// ForLoop body runs first..last inclusive with the index pulled through a
// pure FormatNumber node (re-evaluated every iteration), then completed.
static void testForLoop() {
    FlowGraph g;
    int ev = add<EventNode>(g);
    int lp = add<ForLoopNode>(g);
    g.node(lp)->inputs[1].intValue = 1;
    g.node(lp)->inputs[2].intValue = 3;
    int fmt = add<FormatNumberNode>(g);
    g.node(fmt)->inputs[0].stringValue = "i=";
    int pr = add<ExecPrintNode>(g);
    int done = addPrint(g, "done");
    g.addWire(ev, 0, lp, 0);
    g.addWire(lp, 0, pr, 0);
    g.addWire(lp, 1, done, 0);
    g.addWire(lp, 2, fmt, 1);  // index (Int) -> value (Float): converted
    g.addWire(fmt, 0, pr, 1);
    CHECK(g.wireCount() == 5, "for: int->float wire accepted");
    FlowExecutor ex;
    auto ctx = quietCtx();
    CHECK(ex.runFrom(g, ctx, ev), "for: runs");
    CHECK(joined(ctx.log) == "i=1,i=2,i=3,done", "for: body x3 then completed");

    // Empty range goes straight to completed.
    g.node(lp)->inputs[1].intValue = 5;
    ctx.log.clear();
    CHECK(ex.runFrom(g, ctx, ev) && joined(ctx.log) == "done", "for: empty range");

    // Nested loops: 2 x 2.
    FlowGraph n;
    int nev = add<EventNode>(n);
    int outer = add<ForLoopNode>(n), inner = add<ForLoopNode>(n);
    n.node(outer)->inputs[1].intValue = 0; n.node(outer)->inputs[2].intValue = 1;
    n.node(inner)->inputs[1].intValue = 0; n.node(inner)->inputs[2].intValue = 1;
    int body = addPrint(n, "b"), end = addPrint(n, "end");
    n.addWire(nev, 0, outer, 0);
    n.addWire(outer, 0, inner, 0);
    n.addWire(inner, 0, body, 0);
    n.addWire(outer, 1, end, 0);
    auto nctx = quietCtx();
    CHECK(ex.runFrom(n, nctx, nev), "for: nested runs");
    CHECK(joined(nctx.log) == "b,b,b,b,end", "for: nested 2x2 then end");
}

// While loop whose body changes the blackboard value its condition reads.
static void testWhileWithBlackboard() {
    FlowGraph g;
    int ev = add<EventNode>(g);
    int wl = add<WhileLoopNode>(g);
    int getv = add<GetVariableNode>(g);
    g.node(getv)->inputs[0].stringValue = "n";
    int cmp = add<CompareNode>(g);
    g.node(cmp)->inputs[1].floatValue = 3.0f;
    g.node(cmp)->inputs[2].stringValue = "<";
    int getv2 = add<GetVariableNode>(g);
    g.node(getv2)->inputs[0].stringValue = "n";
    int addn = add<AddNode>(g);
    g.node(addn)->inputs[1].floatValue = 1.0f;
    int setv = add<ExecSetVariableNode>(g);
    g.node(setv)->inputs[1].stringValue = "n";
    int done = addPrint(g, "done");
    g.addWire(ev, 0, wl, 0);
    g.addWire(getv, 0, cmp, 0);
    g.addWire(cmp, 0, wl, 1);
    g.addWire(wl, 0, setv, 0);
    g.addWire(getv2, 0, addn, 0);
    g.addWire(addn, 0, setv, 2);
    g.addWire(wl, 1, done, 0);
    FlowExecutor ex;
    auto ctx = quietCtx();
    CHECK(ex.runFrom(g, ctx, ev), "while: runs");
    CHECK(ctx.blackboard.getFloat("n") == 3.0f, "while: n counted to 3");
    CHECK(joined(ctx.log) == "done", "while: completed fired once");

    // Infinite loop hits the step budget instead of hanging.
    FlowGraph inf;
    int iev = add<EventNode>(inf);
    int iw = add<WhileLoopNode>(inf);
    inf.node(iw)->inputs[1].boolValue = true;
    inf.addWire(iev, 0, iw, 0);
    FlowExecutor ex2;
    ex2.setMaxSteps(1000);
    auto ictx = quietCtx();
    CHECK(!ex2.runFrom(inf, ictx, iev), "while: infinite loop stopped");
    CHECK(ex2.lastError().find("infinite loop") != std::string::npos, "while: step-limit message");
}

static void testDoOnceFlipFlop() {
    FlowGraph g;
    int ev = add<EventNode>(g);
    int sq = add<ExecSequenceNode>(g);
    int once = add<ExecDoOnceNode>(g);
    int ff = add<ExecFlipFlopNode>(g);
    int o = addPrint(g, "once"), a = addPrint(g, "A"), b = addPrint(g, "B");
    g.addWire(ev, 0, sq, 0);
    g.addWire(sq, 0, once, 0);
    g.addWire(once, 0, o, 0);
    g.addWire(sq, 1, ff, 0);
    g.addWire(ff, 0, a, 0);
    g.addWire(ff, 1, b, 0);
    FlowExecutor ex;
    auto ctx = quietCtx();
    for (int i = 0; i < 3; ++i) ex.runFrom(g, ctx, ev);
    CHECK(joined(ctx.log) == "once,A,B,A", "doonce/flipflop: once,A,B,A over 3 runs");
    ex.reset(g);
    ctx.log.clear();
    ex.runFrom(g, ctx, ev);
    CHECK(joined(ctx.log) == "once,A", "reset(): node state cleared via resetState()");
}

static void testEventDelta() {
    FlowGraph g;
    int ev = g.addNode(std::make_unique<EventNode>("Tick"));
    int fmt = add<FormatNumberNode>(g);
    int pr = add<ExecPrintNode>(g);
    g.addWire(ev, 0, pr, 0);
    g.addWire(ev, 1, fmt, 1);
    g.addWire(fmt, 0, pr, 1);
    FlowExecutor ex;
    auto ctx = quietCtx();
    ctx.delta = 0.5f;
    CHECK(ex.fireEvent(g, ctx, "Tick"), "event delta: runs");
    CHECK(ctx.log.size() == 1 && ctx.log[0].rfind("0.5", 0) == 0, "event delta: exposes ctx.delta");
}

static void testErrors() {
    FlowExecutor ex;
    FlowGraph g;
    auto ctx = quietCtx();
    CHECK(!ex.runFrom(g, ctx, 0), "error: invalid entry rejected");

    // Exec cycle without a loop node: A -> B -> A ... overflows the stack.
    FlowGraph c;
    int ev = add<EventNode>(c);
    int a = addPrint(c, "a"), b = addPrint(c, "b");
    c.addWire(ev, 0, a, 0);
    c.addWire(a, 0, b, 0);
    c.addWire(b, 0, a, 0);
    ex.setMaxFlowStack(64);
    auto cctx = quietCtx();
    CHECK(!ex.runFrom(c, cctx, ev), "error: exec cycle detected");
    CHECK(ex.lastError().find("stack overflow") != std::string::npos, "error: stack overflow message");

    // Data cycle between pure nodes.
    FlowGraph d;
    int dev = add<EventNode>(d);
    int p = add<ExecPrintNode>(d);
    int x = add<AddNode>(d), y = add<AddNode>(d);
    int f = add<FormatNumberNode>(d);
    d.addWire(dev, 0, p, 0);
    d.addWire(x, 0, y, 0);
    d.addWire(y, 0, x, 0);
    d.addWire(x, 0, f, 1);
    d.addWire(f, 0, p, 1);
    FlowExecutor ex2;
    auto dctx = quietCtx();
    CHECK(!ex2.runFrom(d, dctx, dev), "error: data cycle detected");
    CHECK(ex2.lastError().find("data cycle") != std::string::npos, "error: data cycle message");
}

static void testWireRules() {
    FlowGraph g;
    int a = add<AddNode>(g), b = add<AddNode>(g), c = add<AddNode>(g);
    int pr = add<ExecPrintNode>(g);
    g.addWire(a, 0, c, 0);
    g.addWire(b, 0, c, 0);  // replaces a -> c.0
    CHECK(g.wireCount() == 1 && g.wires()[0].sourceNode == b, "wire: data input has one feeder (replaced)");
    g.addWire(b, 0, c, 0);
    CHECK(g.wireCount() == 1, "wire: duplicate not added");
    g.addWire(c, 0, c, 1);
    CHECK(g.wireCount() == 1, "wire: self-loop rejected");
    g.addWire(a, 0, pr, 1);  // float -> string
    CHECK(g.wireCount() == 1, "wire: type mismatch still rejected");
    g.addWire(a, 0, pr, 0);  // float -> exec
    CHECK(g.wireCount() == 1, "wire: data -> exec rejected");
    CHECK(g.removeWire(b, 0, c, 0) && g.wireCount() == 0, "wire: removeWire");
    CHECK(!g.removeWire(b, 0, c, 0), "wire: removeWire missing -> false");

    // Exec output drives one target; exec input accepts many.
    FlowGraph e;
    int e1 = add<EventNode>(e), e2 = add<EventNode>(e);
    int p1 = addPrint(e, "1"), p2 = addPrint(e, "2");
    e.addWire(e1, 0, p1, 0);
    e.addWire(e1, 0, p2, 0);  // rewire e1.then -> p2
    CHECK(e.wireCount() == 1 && e.wires()[0].targetNode == p2, "wire: exec output rewired");
    e.addWire(e2, 0, p2, 0);
    CHECK(e.wireCount() == 2, "wire: exec input accepts several sources");
}

static void testSerializeRoundTripAndHardening() {
    FlowGraph g;
    int ev = add<EventNode>(g);
    int lp = add<ForLoopNode>(g);
    g.node(lp)->inputs[1].intValue = 1;
    g.node(lp)->inputs[2].intValue = 2;
    int pr = addPrint(g, "x");
    g.addWire(ev, 0, lp, 0);
    g.addWire(lp, 0, pr, 0);
    std::string json = g.serialize();
    CHECK(json.find("\"exec\"") != std::string::npos, "serialize: exec pin type written");

    FlowGraph h;
    CHECK(h.deserialize(json), "deserialize: round trip");
    CHECK(h.nodeCount() == 3 && h.wireCount() == 2, "deserialize: nodes + wires restored");
    CHECK(h.node(1)->outputs[0].type == PinType::Exec, "deserialize: exec pin type restored");
    FlowExecutor ex;
    auto ctx = quietCtx();
    CHECK(ex.runFrom(h, ctx, 0) && joined(ctx.log) == "x,x", "deserialize: graph runs");

    // Malformed wires (missing field, out of range, type mismatch) are dropped
    // instead of crashing.
    std::string bad = json;
    size_t at = bad.rfind(']');
    bad.insert(at, ",{\"sourceNode\":0},{\"sourceNode\":99,\"sourcePin\":0,\"targetNode\":1,\"targetPin\":0},"
                   "{\"sourceNode\":1,\"sourcePin\":2,\"targetNode\":2,\"targetPin\":0}");
    FlowGraph k;
    CHECK(k.deserialize(bad), "deserialize: malformed wires tolerated");
    CHECK(k.wireCount() == 2, "deserialize: bad wires dropped");
    FlowGraph m;
    CHECK(!m.deserialize("{not json"), "deserialize: invalid JSON rejected");
}

static void testLegacyExecuteUnaffected() {
    // The data-flow executor still evaluates pure graphs (exec pins ignored).
    FlowGraph g;
    int a = add<AddNode>(g);
    g.node(a)->inputs[0].floatValue = 2;
    g.node(a)->inputs[1].floatValue = 3;
    int m = add<MultiplyNode>(g);
    g.node(m)->inputs[1].floatValue = 4;
    g.addWire(a, 0, m, 0);
    FlowExecutor ex;
    FlowContext ctx;
    ex.execute(g, ctx);
    CHECK(g.node(m)->outputs[0].floatValue == 20.0f, "legacy execute: (2+3)*4");
}

int main() {
    testLinearChain();
    testBranch();
    testSequence();
    testForLoop();
    testWhileWithBlackboard();
    testDoOnceFlipFlop();
    testEventDelta();
    testErrors();
    testWireRules();
    testSerializeRoundTripAndHardening();
    testLegacyExecuteUnaffected();
    std::printf("flow_exec_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
