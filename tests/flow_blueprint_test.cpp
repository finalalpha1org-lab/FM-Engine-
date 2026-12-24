// FM Flow — features ported after a line-by-line comparison with open-source
// Blueprint-style node systems:
//   Orchestrator (CraterCrash/godot-orchestrator, Apache-2.0)
//   LiteGraph.js (jagenjo/litegraph.js, MIT)
//   Rete.js engine (retejs/engine, MIT)
//   node-blueprint (imengyu/node-blueprint, MIT)
//   React Flow / xyflow system utils (xyflow/xyflow, MIT)
// See docs/FM_FLOW_GAP_MATRIX.md for the row-by-row mapping.
#include <scripting/Flow.h>

#include <cstdio>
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
static FlowContext quiet() {
    FlowContext c;
    c.echoLog = false;
    return c;
}

// 1. Stable ids (LiteGraph node.id / Orchestrator node id)
static void testStableIds() {
    FlowGraph g;
    int a = add<AddNode>(g), b = add<AddNode>(g), c = add<AddNode>(g);
    int idC = g.node(c)->id;
    CHECK(g.node(a)->id == 1 && g.node(b)->id == 2 && idC == 3, "ids: sequential from 1");
    g.removeNode(a);
    CHECK(g.indexOfId(idC) == 1 && g.findNodeById(idC) == g.node(1), "ids: survive index shift");
    int d = add<AddNode>(g);
    CHECK(g.node(d)->id == 4, "ids: never reused");
    FlowGraph h;
    CHECK(h.deserialize(g.serialize()), "ids: round trip loads");
    CHECK(h.node(1)->id == idC, "ids: preserved by serialize");
    int e = add<AddNode>(h);
    CHECK(h.node(e)->id == 5, "ids: next id continues after load");
}

// 2. Position/size + xyflow getNodesBounds / getNodesInside
static void testLayout() {
    FlowGraph g;
    int a = add<AddNode>(g), b = add<AddNode>(g);
    g.node(a)->position = Vec2{10, 20};
    g.node(a)->size = Vec2{100, 50};
    g.node(b)->position = Vec2{300, 400};
    g.node(b)->size = Vec2{80, 40};
    Vec2 lo{}, hi{};
    CHECK(g.nodesBounds({}, lo, hi) && lo.x == 10 && lo.y == 20 && hi.x == 380 && hi.y == 440, "layout: bounds of all");
    CHECK(g.nodesInside(Vec2{0, 0}, Vec2{200, 200}).size() == 1, "layout: fully inside");
    CHECK(g.nodesInside(Vec2{350, 0}, Vec2{1000, 410}, true).size() == 1, "layout: partial overlap");
    FlowGraph h;
    h.deserialize(g.serialize());
    CHECK(h.node(1)->position.x == 300 && h.node(1)->size.y == 40, "layout: serialized");
}

// 3. Node modes (LiteGraph ALWAYS / NEVER + bypass)
static void testModes() {
    // exec: disabled node ends the chain, bypassed node is skipped through
    FlowGraph g;
    int ev = add<EventNode>(g);
    int a = addPrint(g, "A"), b = addPrint(g, "B"), c = addPrint(g, "C");
    g.addWire(ev, 0, a, 0);
    g.addWire(a, 0, b, 0);
    g.addWire(b, 0, c, 0);
    FlowExecutor ex;
    auto ctx = quiet();
    g.node(b)->mode = FlowNode::Mode::Bypass;
    ex.runFrom(g, ctx, ev);
    CHECK(joined(ctx.log) == "A,C", "mode: bypassed exec node passes through");
    ctx.log.clear();
    g.node(b)->mode = FlowNode::Mode::Disabled;
    ex.runFrom(g, ctx, ev);
    CHECK(joined(ctx.log) == "A", "mode: disabled exec node stops the chain");

    // data, legacy executor: bypassed Multiply passes its first input on
    FlowGraph d;
    int add1 = add<AddNode>(d);
    d.node(add1)->inputs[0].floatValue = 2;
    d.node(add1)->inputs[1].floatValue = 3;
    int mul = add<MultiplyNode>(d);
    d.node(mul)->inputs[1].floatValue = 10;
    int add2 = add<AddNode>(d);
    d.node(add2)->inputs[1].floatValue = 1;
    d.addWire(add1, 0, mul, 0);
    d.addWire(mul, 0, add2, 0);
    FlowContext c2;
    d.node(mul)->mode = FlowNode::Mode::Bypass;
    ex.execute(d, c2);
    CHECK(d.node(add2)->outputs[0].floatValue == 6.0f, "mode: bypass data node = (2+3)+1");
    d.node(mul)->mode = FlowNode::Mode::Disabled;
    d.node(mul)->outputs[0].floatValue = 100;  // stale value is kept
    ex.execute(d, c2);
    CHECK(d.node(add2)->outputs[0].floatValue == 101.0f, "mode: disabled data node keeps last output");
    FlowGraph h;
    h.deserialize(d.serialize());
    CHECK(h.node(mul)->mode == FlowNode::Mode::Disabled, "mode: serialized");
}

// 4. Debugger: breakpoints, pause info, step, resume, global switch
static void testDebugger() {
    FlowGraph g;
    int ev = add<EventNode>(g);
    int a = addPrint(g, "A"), b = addPrint(g, "B"), c = addPrint(g, "C");
    g.addWire(ev, 0, a, 0);
    g.addWire(a, 0, b, 0);
    g.addWire(b, 0, c, 0);
    g.node(b)->breakpoint = FlowNode::Breakpoint::Enabled;
    FlowExecutor ex;
    auto ctx = quiet();
    std::vector<int> traced;
    ex.setTraceCallback([&](int i) { traced.push_back(i); });
    CHECK(ex.runFrom(g, ctx, ev), "debug: run until breakpoint ok");
    CHECK(ex.isPaused() && ex.pausedNode() == b, "debug: paused before B");
    CHECK(joined(ctx.log) == "A", "debug: B not executed yet");
    auto stack = ex.pausedFlowStack();
    CHECK(stack.size() == 3 && stack[0] == ev && stack.back() == b, "debug: flow stack ev,A,B");
    auto pins = ex.pausedPinValues(g);
    CHECK(pins.size() == 1 && pins[0].first == "message" && pins[0].second == "B", "debug: pin values");
    CHECK(!ex.runFrom(g, ctx, ev), "debug: new run refused while paused");
    CHECK(ex.stepNext(g, ctx) && ex.isPaused() && ex.pausedNode() == c, "debug: stepNext pauses at C");
    CHECK(joined(ctx.log) == "A,B", "debug: step executed B");
    CHECK(ex.resume(g, ctx) && !ex.isPaused(), "debug: resume finishes");
    CHECK(joined(ctx.log) == "A,B,C", "debug: all printed");
    CHECK(traced.size() == 4 && traced[2] == b, "debug: trace callback order");
    CHECK(ex.nodeExecutionCounts()[b] == 1, "debug: profiler counts");

    ctx.log.clear();
    ex.setBreakpointsEnabled(false);
    ex.runFrom(g, ctx, ev);
    CHECK(!ex.isPaused() && joined(ctx.log) == "A,B,C", "debug: global disable ignores breakpoints");
    ex.setBreakpointsEnabled(true);
    g.node(b)->breakpoint = FlowNode::Breakpoint::Disabled;
    ctx.log.clear();
    ex.runFrom(g, ctx, ev);
    CHECK(!ex.isPaused(), "debug: disabled breakpoint ignored");

    // Graph edited while paused -> resume refuses (indices may be stale)
    g.node(b)->breakpoint = FlowNode::Breakpoint::Enabled;
    ex.runFrom(g, ctx, ev);
    add<AddNode>(g);
    CHECK(!ex.resume(g, ctx) && ex.lastError().find("changed") != std::string::npos, "debug: edit while paused cancels");
    FlowGraph h;
    h.deserialize(g.serialize());
    CHECK(h.node(b)->breakpoint == FlowNode::Breakpoint::Enabled, "debug: breakpoint serialized");
}

// 5. Wildcard pins
static void testAnyPins() {
    FlowGraph g;
    int v = add<MakeVec3Node>(g);
    g.node(v)->inputs[0].floatValue = 1;
    g.node(v)->inputs[1].floatValue = 2;
    g.node(v)->inputs[2].floatValue = 3;
    int r = add<RerouteNode>(g);
    int brk = add<BreakVec3Node>(g);
    g.addWire(v, 0, r, 0);
    g.addWire(r, 0, brk, 0);
    CHECK(g.wireCount() == 2, "any: vec3 -> any -> vec3 wires accepted");
    FlowExecutor ex;
    FlowContext ctx;
    ex.execute(g, ctx);
    CHECK(g.node(r)->outputs[0].valueType == PinType::Vec3, "any: reroute tracks value type");
    CHECK(g.node(brk)->outputs[1].floatValue == 2.0f, "any: value flows through");
    int ev = add<EventNode>(g);
    g.addWire(ev, 0, r, 0);
    CHECK(g.wireCount() == 2, "any: exec cannot connect to any");

    FlowGraph s;
    int sel = add<SelectNode>(s);
    int fa = add<AddNode>(s);
    s.node(fa)->inputs[0].floatValue = 7;
    int ti = add<ToIntNode>(s);
    s.addWire(fa, 0, sel, 0);
    s.addWire(sel, 0, ti, 0);
    s.node(sel)->inputs[2].boolValue = true;
    ex.execute(s, ctx);
    CHECK(s.node(ti)->outputs[0].intValue == 7, "any: select a (float->any->float)");
    s.node(sel)->inputs[2].boolValue = false;
    s.node(sel)->inputs[1].valueType = PinType::Float;
    s.node(sel)->inputs[1].floatValue = 9;
    ex.execute(s, ctx);
    CHECK(s.node(ti)->outputs[0].intValue == 9, "any: select b default");
}

// 6. Connection hooks
struct PickyNode : FlowNode {
    int connects = 0, disconnects = 0;
    PickyNode() {
        type = "Picky";
        inputs.push_back({"x", PinType::Float});
        inputs.push_back({"y", PinType::Float});
    }
    bool canConnectInput(int pin, const FlowPin&) const override { return pin == 0; }
    void onPinConnected(int, bool isInput) override { if (isInput) ++connects; }
    void onPinDisconnected(int, bool isInput) override { if (isInput) ++disconnects; }
    void execute(FlowContext&) override {}
};
static void testHooks() {
    FlowGraph g;
    int a = add<AddNode>(g);
    int p = add<PickyNode>(g);
    auto* pk = static_cast<PickyNode*>(g.node(p));
    g.addWire(a, 0, p, 1);
    CHECK(g.wireCount() == 0, "hooks: canConnectInput veto");
    g.addWire(a, 0, p, 0);
    CHECK(g.wireCount() == 1 && pk->connects == 1, "hooks: onPinConnected");
    unsigned rev = g.revision();
    g.removeWire(a, 0, p, 0);
    CHECK(pk->disconnects == 1 && g.revision() != rev, "hooks: onPinDisconnected + revision");
}

// 7+8. Exec-input awareness: ForLoop break -> aborted; ForEach
static void testLoopsBreak() {
    FlowGraph g;
    int ev = add<EventNode>(g);
    int lp = add<ForLoopNode>(g);
    g.node(lp)->inputs[1].intValue = 0;
    g.node(lp)->inputs[2].intValue = 9;
    int fmt = add<FormatNumberNode>(g);
    int pr = add<ExecPrintNode>(g);
    int br = add<ExecBranchNode>(g);
    int cmp = add<CompareNode>(g);
    g.node(cmp)->inputs[1].floatValue = 2;
    g.node(cmp)->inputs[2].stringValue = ">=";
    int done = addPrint(g, "completed"), ab = addPrint(g, "aborted");
    g.addWire(ev, 0, lp, 0);
    g.addWire(lp, 0, pr, 0);
    g.addWire(lp, 2, fmt, 1);
    g.addWire(fmt, 0, pr, 1);
    g.addWire(pr, 0, br, 0);
    g.addWire(lp, 2, cmp, 0);
    g.addWire(cmp, 0, br, 1);
    g.addWire(br, 0, lp, 3);  // index >= 2 -> break
    g.addWire(lp, 1, done, 0);
    g.addWire(lp, 3, ab, 0);
    FlowExecutor ex;
    auto ctx = quiet();
    CHECK(ex.runFrom(g, ctx, ev), "break: runs");
    CHECK(joined(ctx.log) == "0,1,2,aborted", "break: stops at 2 and fires aborted");

    FlowGraph f;
    int fev = add<EventNode>(f);
    int fe = add<ForEachNode>(f);
    f.node(fe)->inputs[1].stringValue = "xs";
    int ffmt = add<FormatNumberNode>(f);
    int fpr = add<ExecPrintNode>(f);
    int fdone = addPrint(f, "end");
    f.addWire(fev, 0, fe, 0);
    f.addWire(fe, 0, fpr, 0);
    f.addWire(fe, 2, ffmt, 1);
    f.addWire(ffmt, 0, fpr, 1);
    f.addWire(fe, 1, fdone, 0);
    auto fctx = quiet();
    fctx.arrays["xs"] = {5, 6, 7};
    CHECK(ex.runFrom(f, fctx, fev) && joined(fctx.log) == "5,6,7,end", "foreach: elements then completed");
    fctx.log.clear();
    fctx.arrays["xs"].clear();
    CHECK(ex.runFrom(f, fctx, fev) && joined(fctx.log) == "end", "foreach: empty array");
}

// 9. Latent Delay (Orchestrator delay / VisualScript yield)
static void testLatent() {
    FlowGraph g;
    int ev = add<EventNode>(g);
    int sq = add<ExecSequenceNode>(g, 2);
    int dl = add<ExecDelayNode>(g);
    g.node(dl)->inputs[1].floatValue = 0.5f;
    int late = addPrint(g, "late"), now = addPrint(g, "now");
    g.addWire(ev, 0, sq, 0);
    g.addWire(sq, 0, dl, 0);
    g.addWire(dl, 0, late, 0);
    g.addWire(sq, 1, now, 0);
    FlowExecutor ex;
    auto ctx = quiet();
    CHECK(ex.runFrom(g, ctx, ev), "latent: runs");
    CHECK(joined(ctx.log) == "now" && ex.pendingLatentCount() == 1, "latent: rest of event continues immediately");
    ex.runFrom(g, ctx, ev);  // retrigger while pending: ignored
    CHECK(ex.pendingLatentCount() == 1, "latent: retrigger ignored while pending");
    ex.tick(g, ctx, 0.3f);
    CHECK(joined(ctx.log) == "now,now", "latent: not yet after 0.3s");
    CHECK(ex.tick(g, ctx, 0.3f), "latent: tick ok");
    CHECK(joined(ctx.log) == "now,now,late" && ex.pendingLatentCount() == 0, "latent: fires after 0.6s");
    ex.runFrom(g, ctx, ev);
    CHECK(ex.pendingLatentCount() == 1, "latent: can trigger again after firing");
    ex.cancelPending();
    CHECK(ex.pendingLatentCount() == 0, "latent: cancelPending");
    ex.reset(g);
    ctx.log.clear();
    ex.runFrom(g, ctx, ev);
    add<AddNode>(g);  // structural edit while pending
    CHECK(!ex.tick(g, ctx, 1.0f) && joined(ctx.log) == "now", "latent: cancelled when graph changes");
}

// 10. Switch / Chance / Random / Comment / Make-Break
static void testControlNodes() {
    FlowGraph g;
    int ev = add<EventNode>(g);
    int sw = add<SwitchIntNode>(g, std::vector<int>{10, 20});
    int d = addPrint(g, "default"), c10 = addPrint(g, "ten"), c20 = addPrint(g, "twenty");
    g.addWire(ev, 0, sw, 0);
    g.addWire(sw, 0, d, 0);
    g.addWire(sw, 1, c10, 0);
    g.addWire(sw, 2, c20, 0);
    FlowExecutor ex;
    auto ctx = quiet();
    const int vals[] = {20, 10, 5};
    for (int v : vals) { g.node(sw)->inputs[1].intValue = v; ex.runFrom(g, ctx, ev); }
    CHECK(joined(ctx.log) == "twenty,ten,default", "switch int: cases + default");
    // dynamic case via addCase, survives serialize
    static_cast<SwitchIntNode*>(g.node(sw))->addCase(30);
    int c30 = addPrint(g, "thirty");
    g.addWire(sw, 3, c30, 0);
    FlowGraph h;
    CHECK(h.deserialize(g.serialize()), "switch int: round trip");
    h.node(sw)->inputs[1].intValue = 30;
    auto hctx = quiet();
    ex.runFrom(h, hctx, ev);
    CHECK(joined(hctx.log) == "thirty", "switch int: added case after load");

    FlowGraph s;
    int sev = add<EventNode>(s);
    int ss = add<SwitchStringNode>(s, std::vector<std::string>{"idle", "run"});
    int si = addPrint(s, "I"), sr = addPrint(s, "R"), sd = addPrint(s, "D");
    s.addWire(sev, 0, ss, 0);
    s.addWire(ss, 0, sd, 0);
    s.addWire(ss, 1, si, 0);
    s.addWire(ss, 2, sr, 0);
    auto sctx = quiet();
    const char* names[] = {"run", "idle", "jump"};
    for (const char* v : names) { s.node(ss)->inputs[1].stringValue = v; ex.runFrom(s, sctx, sev); }
    CHECK(joined(sctx.log) == "R,I,D", "switch string");

    // Chance: deterministic with a seed; ~50% split; 0% / 100% exact
    FlowGraph c;
    int cev = add<EventNode>(c);
    int ch = add<ChanceNode>(c);
    int w = addPrint(c, "w"), o = addPrint(c, "o");
    c.addWire(cev, 0, ch, 0);
    c.addWire(ch, 0, w, 0);
    c.addWire(ch, 1, o, 0);
    auto cctx = quiet();
    cctx.seed(42);
    for (int i = 0; i < 1000; ++i) ex.runFrom(c, cctx, cev);
    int within = 0;
    for (auto& l : cctx.log) within += l == "w";
    CHECK(within > 400 && within < 600, "chance: ~50% within");
    auto cctx2 = quiet();
    cctx2.seed(42);
    for (int i = 0; i < 1000; ++i) ex.runFrom(c, cctx2, cev);
    CHECK(cctx2.log == cctx.log, "chance: seeded RNG is reproducible");
    c.node(ch)->inputs[1].floatValue = 0;
    cctx.log.clear();
    for (int i = 0; i < 50; ++i) ex.runFrom(c, cctx, cev);
    CHECK(joined(cctx.log).find('w') == std::string::npos, "chance: 0% never within");

    FlowGraph r;
    int rev = add<EventNode>(r);
    int rn = add<RandomExecNode>(r, 3);
    int r0 = addPrint(r, "0"), r1 = addPrint(r, "1"), r2 = addPrint(r, "2");
    r.addWire(rev, 0, rn, 0);
    r.addWire(rn, 0, r0, 0);
    r.addWire(rn, 1, r1, 0);
    r.addWire(rn, 2, r2, 0);
    auto rctx = quiet();
    for (int i = 0; i < 300; ++i) ex.runFrom(r, rctx, rev);
    int cnt[3] = {0, 0, 0};
    for (auto& l : rctx.log) cnt[l[0] - '0']++;
    CHECK(cnt[0] > 50 && cnt[1] > 50 && cnt[2] > 50 && rctx.log.size() == 300, "random: all outputs fire");

    FlowGraph m;
    int cm = add<CommentNode>(m, "AI section");
    m.node(cm)->size = Vec2{400, 300};
    int mk = add<MakeVec2Node>(m);
    m.node(mk)->inputs[0].floatValue = 4;
    m.node(mk)->inputs[1].floatValue = 5;
    int bk = add<BreakVec2Node>(m);
    m.addWire(mk, 0, bk, 0);
    FlowContext mctx;
    CHECK(ex.execute(m, mctx) && m.node(bk)->outputs[1].floatValue == 5, "make/break vec2");
    FlowGraph mh;
    mh.deserialize(m.serialize());
    CHECK(static_cast<CommentNode*>(mh.node(cm))->text() == "AI section", "comment: text serialized");
}

// 11. Custom events (EmitEvent -> Event with payload), recursion guard
static void testCustomEvents() {
    FlowGraph g;
    int start = add<EventNode>(g, "Start");
    int emit = add<EmitEventNode>(g);
    g.node(emit)->inputs[1].stringValue = "Damage";
    g.node(emit)->inputs[2].floatValue = 25;
    int after = addPrint(g, "after");
    g.addWire(start, 0, emit, 0);
    g.addWire(emit, 0, after, 0);
    int handler = add<EventNode>(g, "Damage");
    int fmt = add<FormatNumberNode>(g);
    g.node(fmt)->inputs[0].stringValue = "hp-";
    int pr = add<ExecPrintNode>(g);
    g.addWire(handler, 0, pr, 0);
    g.addWire(handler, 2, fmt, 1);
    g.addWire(fmt, 0, pr, 1);
    FlowExecutor ex;
    auto ctx = quiet();
    CHECK(ex.fireEvent(g, ctx, "Start"), "event: emit runs");
    CHECK(joined(ctx.log) == "hp-25,after", "event: handler runs synchronously with payload");

    FlowGraph rec;  // event that emits itself
    int e = add<EventNode>(rec, "Loop");
    int em = add<EmitEventNode>(rec);
    rec.node(em)->inputs[1].stringValue = "Loop";
    rec.addWire(e, 0, em, 0);
    FlowExecutor ex2;
    ex2.setMaxEventDepth(8);
    auto rctx = quiet();
    CHECK(!ex2.fireEvent(rec, rctx, "Loop"), "event: infinite recursion stopped");
    CHECK(ex2.lastError().find("recursion") != std::string::npos, "event: recursion message");
}

// 12. Dynamic pins with wire fix-ups
static void testDynamicPins() {
    FlowGraph g;
    int ev = add<EventNode>(g);
    int sq = add<ExecSequenceNode>(g, 2);
    int a = addPrint(g, "A"), b = addPrint(g, "B"), m = addPrint(g, "M");
    g.addWire(ev, 0, sq, 0);
    g.addWire(sq, 0, a, 0);
    g.addWire(sq, 1, b, 0);
    int pin = g.insertOutputPin(sq, FlowPin{"then mid", PinType::Exec}, 1);
    CHECK(pin == 1 && g.isOutputConnected(sq, 2), "pins: insert shifts later wires");
    g.addWire(sq, 1, m, 0);
    FlowExecutor ex;
    auto ctx = quiet();
    ex.runFrom(g, ctx, ev);
    CHECK(joined(ctx.log) == "A,M,B", "pins: inserted output runs in order");
    CHECK(g.removeOutputPin(sq, 0) && !g.isOutputConnected(sq, 2), "pins: remove drops wire + shifts");
    ctx.log.clear();
    ex.runFrom(g, ctx, ev);
    CHECK(joined(ctx.log) == "M,B", "pins: after removal");
    CHECK(!g.removeInputPin(sq, 5), "pins: bad index rejected");
}

// 13. Clipboard: export / import / duplicate with id remap
static void testClipboard() {
    FlowGraph g;
    int a = add<AddNode>(g), b = add<MultiplyNode>(g), c = add<AddNode>(g);
    g.node(a)->inputs[0].floatValue = 2;
    g.node(a)->position = Vec2{100, 100};
    g.addWire(a, 0, b, 0);
    g.addWire(b, 0, c, 0);
    std::string clip = g.exportNodes({a, b});
    auto pasted = g.importNodes(clip, Vec2{50, 0});
    CHECK(pasted.size() == 2 && g.nodeCount() == 5, "clipboard: two nodes pasted");
    CHECK(g.wireCount() == 3, "clipboard: only the internal wire copied");
    CHECK(g.node(pasted[0])->id != g.node(a)->id, "clipboard: fresh ids");
    CHECK(g.node(pasted[0])->position.x == 150, "clipboard: offset applied");
    CHECK(g.node(pasted[0])->inputs[0].floatValue == 2, "clipboard: default values kept");
    CHECK(g.isInputConnected(pasted[1], 0), "clipboard: wire remapped to pasted nodes");
    auto dup = g.duplicateNodes({c});
    CHECK(dup.size() == 1 && g.node(dup[0])->type == "Add", "clipboard: duplicate");
    CHECK(g.importNodes("{oops").empty(), "clipboard: bad json -> nothing");
}

// 14. Queries (xyflow getIncomers/getOutgoers, LiteGraph getAncestors...)
static void testQueries() {
    FlowGraph g;
    int a = add<AddNode>(g), b = add<AddNode>(g), c = add<MultiplyNode>(g), d = add<AddNode>(g);
    g.node(c)->label = "Scale";
    g.addWire(a, 0, c, 0);
    g.addWire(b, 0, c, 1);
    g.addWire(c, 0, d, 0);
    CHECK(g.incomers(c).size() == 2 && g.outgoers(c) == std::vector<int>{d}, "query: incomers/outgoers");
    CHECK((g.ancestors(d) == std::vector<int>{a, b, c}), "query: ancestors");
    CHECK(g.isInputConnected(c, 1) && !g.isInputConnected(d, 1), "query: isInputConnected");
    CHECK(g.isOutputConnected(c, 0) && !g.isOutputConnected(d, 0), "query: isOutputConnected");
    CHECK(g.findNodesByType("Add").size() == 3 && g.findNodeByLabel("Scale") == c, "query: find by type/label");
    CHECK(g.connectedWires(c).size() == 3, "query: connectedWires");
}

// 15. Typed graph variables
static void testVariables() {
    FlowGraph g;
    FlowPin hp{"", PinType::Int};
    hp.intValue = 100;
    g.declareVariable("hp", hp, "player health");
    FlowPin dir{"", PinType::Vec2};
    dir.vec2Value = Vec2{1, 0};
    g.declareVariable("dir", dir);
    int ev = add<EventNode>(g);
    int get = add<GetVarNode>(g, "hp", PinType::Int);
    int set = add<SetVarNode>(g, "hp", PinType::Int);
    int addn = add<AddNode>(g);
    g.node(addn)->inputs[1].floatValue = -10;
    g.addWire(ev, 0, set, 0);
    g.addWire(get, 0, addn, 0);   // int -> float
    g.addWire(addn, 0, set, 2);   // float -> int
    FlowGraph h;
    CHECK(h.deserialize(g.serialize()), "vars: round trip");
    CHECK(h.variables().size() == 2 && h.findVariable("hp")->description == "player health", "vars: restored");
    CHECK(h.node(get)->outputs[0].type == PinType::Int, "vars: typed GetVar pin restored");
    auto ctx = quiet();
    h.applyVariableDefaults(ctx.blackboard);
    CHECK(ctx.blackboard.getInt("hp") == 100 && ctx.blackboard.getVec2("dir").x == 1, "vars: defaults applied");
    FlowExecutor ex;
    ex.runFrom(h, ctx, ev);
    ex.runFrom(h, ctx, ev);
    CHECK(ctx.blackboard.getInt("hp") == 80, "vars: get/set over two runs");
}

// 16. Versioned serialization
static void testVersion() {
    FlowGraph g;
    add<AddNode>(g);
    std::string json = g.serialize();
    CHECK(json.find("\"version\":2") != std::string::npos || json.find("\"version\": 2") != std::string::npos,
          "version: writes v2");
    FlowGraph h;
    std::string v1 = R"({"version":1,"nodes":[{"type":"Add","label":"Add","inputs":[{"name":"a","type":"float","value":4},{"name":"b","type":"float","value":5}],"outputs":[{"name":"result","type":"float"}]}],"wires":[]})";
    CHECK(h.deserialize(v1) && h.nodeCount() == 1 && h.node(0)->id == 1, "version: v1 file loads (ids assigned)");
    std::string v99 = R"({"version":99,"nodes":[],"wires":[]})";
    CHECK(!h.deserialize(v99), "version: newer format refused");
    CHECK(h.nodeCount() == 1, "version: refused load leaves graph intact");
}

// 17. Legacy executor: closed Gate now blocks the whole downstream chain
static void testGateTransitive() {
    FlowGraph g;
    int gate = add<GateNode>(g);
    int a = add<AddNode>(g), b = add<AddNode>(g);
    g.node(a)->inputs[1].floatValue = 1;
    g.node(b)->inputs[1].floatValue = 1;
    int src = add<AddNode>(g);
    g.node(src)->inputs[0].floatValue = 4;
    g.addWire(src, 0, gate, 1);
    g.addWire(gate, 1, a, 0);
    CHECK(g.wireCount() == 2, "gate: pass-through pins wireable");
    g.addWire(a, 0, b, 0);
    g.node(gate)->inputs[0].boolValue = true;
    FlowExecutor ex0;
    FlowContext c0;
    ex0.execute(g, c0);
    CHECK(g.node(b)->outputs[0].floatValue == 6.0f, "gate: open passes value (4+1+1)");
    g.node(gate)->inputs[0].boolValue = false;
    FlowExecutor ex;
    FlowContext ctx;
    g.node(b)->outputs[0].floatValue = -1;
    ex.execute(g, ctx);
    CHECK(g.node(b)->outputs[0].floatValue == -1, "gate: grandchild of closed gate skipped");
}

int main() {
    testStableIds();
    testLayout();
    testModes();
    testDebugger();
    testAnyPins();
    testHooks();
    testLoopsBreak();
    testLatent();
    testControlNodes();
    testCustomEvents();
    testDynamicPins();
    testClipboard();
    testQueries();
    testVariables();
    testVersion();
    testGateTransitive();
    std::printf("flow_blueprint_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
