// FM Flow — the three Blueprint features that were still open in
// docs/FM_FLOW_GAP_MATRIX.md:
//   1. Function graphs  (Orchestrator OScriptFunction + FunctionEntry /
//      FunctionResult / CallScriptFunction; Unreal Blueprint functions)
//   2. Split / recombine struct pins (Orchestrator OScriptNodePin::split /
//      recombine, Unreal SplitStructPin)
//   3. Node reconstruction that keeps wires (Orchestrator reconstruct_node,
//      Unreal ReconstructNode + orphaned pins)
#include <scripting/Flow.h>
#include <rendering/MaterialNodes.h>

#include <cmath>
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
static int countWires(const FlowGraph& g, int node, int pin, bool input) {
    int n = 0;
    for (const auto& w : g.wires())
        if (input ? (w.targetNode == node && w.targetPin == pin) : (w.sourceNode == node && w.sourcePin == pin)) ++n;
    return n;
}
static int setVar(FlowGraph& g, const std::string& name, PinType t = PinType::Float) {
    return add<SetVarNode>(g, name, t);
}

// ============================================================================
// 1. Split struct pins
// ============================================================================
static void testSplitBasics() {
    FlowGraph g;
    int len = add<LengthVectorNode>(g);   // in: vec (Vec3)
    int a = add<AddNode>(g);              // out: result (Float)
    int mul = add<MultiplyNode>(g);       // in: a, b (Float)
    CHECK(g.canSplitPin(len, 0, true), "vec3 input can split");
    CHECK(!g.canSplitPin(mul, 0, true), "float input cannot split");
    CHECK(!g.canSplitPin(len, 5, true), "bad pin index cannot split");
    CHECK(!g.recombinePin(len, 0, true), "recombine of unsplit pin fails");
    CHECK(g.splitPin(len, 0, true), "split vec3 input");
    CHECK(!g.splitPin(len, 0, true), "split twice fails");
    CHECK(g.node(len)->inputs[0].split, "split flag set");

    auto slots = g.pinSlots(len, true);
    CHECK(slots.size() == 3, "three sub-pin slots");
    CHECK(slots.size() == 3 && slots[0].name == "vec.x" && slots[2].name == "vec.z", "dotted sub-pin names");
    CHECK(slots.size() == 3 && slots[1].comp == 1 && slots[1].type == PinType::Float, "sub-pin is a float component");
    CHECK(g.slotIndex(len, 0, 2, true) == 2 && g.slotIndex(len, 0, -1, true) == -1, "slot index lookup");

    // Wiring rules.
    CHECK(!g.canLink(a, 0, -1, len, 0, -1).empty(), "whole-pin wire into split pin refused");
    CHECK(g.canLink(a, 0, -1, len, 0, -1).find("split") != std::string::npos, "refusal explains the split");
    CHECK(!g.addComponentWire(a, 0, -1, mul, 0, 0), "component wire into unsplit pin refused");
    CHECK(!g.addComponentWire(a, 0, -1, len, 0, 3), "component out of range refused");
    CHECK(g.addComponentWire(a, 0, -1, len, 0, 0), "float -> vec.x wire");
    CHECK(g.wireCount() == 1 && g.wires()[0].targetComp == 0, "wire stores target component");
    CHECK(!g.canSplitPin(len, 0, true) && !g.canRecombinePin(len, 0, true), "connected split pin cannot recombine");

    // Defaults of the unwired components + evaluation: (3, 0, 4) -> 5.
    g.node(a)->inputs[0].floatValue = 1;
    g.node(a)->inputs[1].floatValue = 2;
    CHECK(g.setComponentDefault(len, 0, 2, 4.0f), "set sub-pin default");
    CHECK(!g.setComponentDefault(len, 0, 3, 1.0f), "sub-pin default out of range refused");
    g.node(len)->inputs[0].vec3Value.y = 0;
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.execute(g, ctx), "data graph with split input runs");
    CHECK(near(g.node(len)->outputs[0].floatValue, 5.0f), "length(3,0,4) = 5 through a split pin");

    // One source per component; another component can take its own wire.
    int b = add<AddNode>(g);
    g.node(b)->inputs[0].floatValue = 10;
    CHECK(g.addComponentWire(b, 0, -1, len, 0, 0), "rewire vec.x replaces old source");
    CHECK(g.wireCount() == 1, "still one wire on vec.x");
    CHECK(g.addComponentWire(a, 0, -1, len, 0, 1), "second component wired");
    CHECK(g.wireCount() == 2, "two component wires coexist");
    ctx = quiet();
    ex.execute(g, ctx);
    CHECK(near(g.node(len)->outputs[0].floatValue, std::sqrt(100.0f + 9.0f + 16.0f)), "length(10,3,4)");

    // Recombine once no component is wired; sub-pin values fold back.
    CHECK(g.removeComponentWire(b, 0, -1, len, 0, 0), "remove component wire");
    CHECK(!g.removeComponentWire(b, 0, -1, len, 0, 0), "remove twice reports false");
    CHECK(!g.removeWire(a, 0, len, 0), "removeWire does not touch component wires");
    CHECK(g.removeComponentWire(a, 0, -1, len, 0, 1), "remove second component wire");
    CHECK(g.recombinePin(len, 0, true), "recombine after unwiring");
    CHECK(!g.node(len)->inputs[0].split, "split flag cleared");
    CHECK(near(g.node(len)->inputs[0].vec3Value.z, 4.0f), "sub-pin default folded into vector");
    g.addWire(a, 0, len, 0);
    CHECK(g.wireCount() == 0, "float into whole vec3 pin still refused");
}

static void testSplitOutputsAndTypes() {
    FlowGraph g;
    int av = add<AddVectorNode>(g);   // out result Vec3
    int m = add<MultiplyNode>(g);
    int len = add<LengthVectorNode>(g);
    g.node(av)->inputs[0].vec3Value = Vec3(1, 2, 3);
    g.node(av)->inputs[1].vec3Value = Vec3(10, 20, 30);
    CHECK(g.splitPin(av, 0, false), "split vec3 output");
    CHECK(!g.addComponentWire(av, 0, -1, m, 0, -1), "whole wire from split output refused");
    CHECK(g.addComponentWire(av, 0, 2, m, 0, -1), "result.z -> multiply.a");
    g.node(m)->inputs[1].floatValue = 2;
    FlowExecutor ex;
    FlowContext ctx = quiet();
    ex.execute(g, ctx);
    CHECK(near(g.node(m)->outputs[0].floatValue, 66.0f), "(3+30)*2 read from a split output component");

    // Component -> component (split output into split input).
    CHECK(g.splitPin(len, 0, true), "split length input");
    CHECK(g.addComponentWire(av, 0, 0, len, 0, 0), "result.x -> vec.x");
    g.node(len)->inputs[0].vec3Value = Vec3(0, 0, 0);
    ctx = quiet();
    ex.execute(g, ctx);
    CHECK(near(g.node(len)->outputs[0].floatValue, 11.0f), "component-to-component wire");

    // Int -> component converts.
    FlowGraph g2;
    int ti = add<ToIntNode>(g2);
    int len2 = add<LengthVectorNode>(g2);
    g2.node(ti)->inputs[0].floatValue = 7.9f;
    g2.splitPin(len2, 0, true);
    CHECK(g2.addComponentWire(ti, 0, -1, len2, 0, 1), "int -> component accepted");
    ctx = quiet();
    ex.execute(g2, ctx);
    CHECK(near(g2.node(len2)->outputs[0].floatValue, 7.0f), "int converted into float component");

    // Bool -> component refused; vec3 -> component refused.
    FlowGraph g3;
    int nb = add<NotNode>(g3);
    int len3 = add<LengthVectorNode>(g3);
    int av3 = add<AddVectorNode>(g3);
    g3.splitPin(len3, 0, true);
    CHECK(!g3.addComponentWire(nb, 0, -1, len3, 0, 0), "bool -> component refused");
    CHECK(!g3.addComponentWire(av3, 0, -1, len3, 0, 0), "vec3 -> component refused");

    // Helpers.
    CHECK(pinComponentCount(PinType::Vec4) == 4 && pinComponentCount(PinType::Float) == 0, "component counts");
    CHECK(pinComponentIndex(PinType::Vec4, "a") == 3 && pinComponentIndex(PinType::Vec2, "z") == -1, "component names");
    CHECK(std::string(pinComponentName(PinType::Vec3, 1)) == "y", "component name y");
}

static void testSplitExecAndSerialize() {
    FlowGraph g;
    int ev = add<EventNode>(g, "Start");
    int sv = setVar(g, "pos", PinType::Vec3);
    int a = add<AddNode>(g);
    g.addWire(ev, 0, sv, 0);
    CHECK(g.splitPin(sv, 2, true), "split SetVar vec3 value");
    g.node(sv)->inputs[2].vec3Value = Vec3(0, 5, 6);
    g.node(a)->inputs[0].floatValue = 2;
    g.node(a)->inputs[1].floatValue = 2;
    CHECK(g.addComponentWire(a, 0, -1, sv, 2, 0), "add -> pos.x");
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.fireEvent(g, ctx, "Start"), "exec run with split input");
    Vec3 p = ctx.blackboard.getVec3("pos");
    CHECK(near(p.x, 4) && near(p.y, 5) && near(p.z, 6), "exec pull fills one component, keeps defaults");

    std::string json = g.serialize();
    CHECK(json.find("\"version\":3") != std::string::npos, "split graph saves as version 3");
    CHECK(json.find("\"split\":true") != std::string::npos, "split flag saved");
    CHECK(json.find("\"targetComp\":0") != std::string::npos, "component wire saved");
    FlowGraph h;
    CHECK(h.deserialize(json), "split graph loads");
    CHECK(h.node(sv)->inputs[2].split && h.wireCount() == 2, "split + wires restored");
    CHECK(h.wires()[1].targetComp == 0 || h.wires()[0].targetComp == 0, "component restored");
    FlowContext ctx2 = quiet();
    CHECK(ex.fireEvent(h, ctx2, "Start") && near(ctx2.blackboard.getVec3("pos").x, 4), "loaded graph runs the same");

    // Clipboard keeps component wires.
    auto added = h.importNodes(h.exportNodes({sv, a}), Vec2{50, 50});
    CHECK(added.size() == 2, "paste split nodes");
    bool compWire = false;
    for (const auto& w : h.wires()) if (w.targetNode == added[0] && w.targetComp == 0) compWire = true;
    CHECK(compWire, "pasted component wire");

    // Plain graphs remain version 2; split on non-composite JSON ignored.
    FlowGraph plain;
    add<AddNode>(plain);
    CHECK(plain.serialize().find("\"version\":2") != std::string::npos, "plain graph stays version 2");
    FlowGraph bad;
    CHECK(bad.deserialize(R"({"version":3,"nodes":[{"type":"Add","inputs":[{"name":"a","type":"float","split":true},{"name":"b","type":"float"}],"outputs":[{"name":"result","type":"float"}]}],"wires":[]})"),
          "v3 doc loads");
    CHECK(!bad.node(0)->inputs[0].split, "split ignored on a float pin");
    FlowGraph future;
    // Format 4 (macros / libraries) is current; the next one is refused.
    CHECK(!future.deserialize(R"({"version":5,"nodes":[],"wires":[]})"), "version 5 refused");
}

static void testSplitWgsl() {
    FlowGraph g;
    int uv = add<UVInputNode>(g);
    int out = add<PBRMaterialOutputNode>(g);
    // Split the albedo input (Vec4) and drive .x from uv.y.
    int albedo = -1;
    for (int i = 0; i < (int)g.node(out)->inputs.size(); ++i)
        if (g.node(out)->inputs[i].type == PinType::Vec4) { albedo = i; break; }
    CHECK(albedo >= 0, "material output has a vec4 input");
    CHECK(g.splitPin(uv, 0, false), "split uv output");
    CHECK(g.splitPin(out, albedo, true), "split albedo input");
    CHECK(g.addComponentWire(uv, 0, 1, out, albedo, 0), "uv.y -> albedo.r");
    std::string wgsl = emitMaterialWGSL(g);
    CHECK(wgsl.find(".y") != std::string::npos, "WGSL swizzles the source component");
    CHECK(wgsl.find("vec4<f32>(o0_0.y") != std::string::npos, "WGSL composes the split input");
}

// ============================================================================
// 2. Node reconstruction
// ============================================================================
struct DiscCounter : FlowNode {
    int disconnects = 0;
    FlowGraph* graph = nullptr;
    bool reenter = false;
    FlowGraph::ReconstructReport inner;
    DiscCounter() {
        type = "DiscCounter";
        label = "DiscCounter";
        inputs.push_back({"in", PinType::Float});
        outputs.push_back({"out", PinType::Float});
    }
    void execute(FlowContext&) override { outputs[0].floatValue = inputs[0].floatValue; }
    void onPinDisconnected(int, bool) override {
        ++disconnects;
        if (reenter && graph) inner = graph->reconstructNode(0, std::vector<FlowPin>{}, std::vector<FlowPin>{});
    }
};
struct VetoNode : FlowNode {
    VetoNode() {
        type = "VetoNode";
        label = "Veto";
        inputs.push_back({"x", PinType::Float});
    }
    void execute(FlowContext&) override {}
    bool canConnectInput(int, const FlowPin& src) const override { return src.type != PinType::Int; }
};
struct ReconCounter : FlowNode {
    int reconstructed = 0;
    ReconCounter() {
        type = "ReconCounter";
        inputs.push_back({"a", PinType::Float});
        inputs.push_back({"b", PinType::Float});
        outputs.push_back({"r", PinType::Float});
    }
    void execute(FlowContext&) override { outputs[0].floatValue = inputs[0].floatValue - inputs[1].floatValue; }
    void onReconstructed() override { ++reconstructed; }
};

static void testReconstructRetype() {
    FlowGraph g;
    int gv = add<GetVarNode>(g, "hp", PinType::Float);
    int a = add<AddNode>(g);
    g.addWire(gv, 0, a, 0);
    CHECK(g.wireCount() == 1, "setup wire");
    auto r = g.setPinType(gv, 0, false, PinType::Int);
    CHECK(r.ok && r.kept == 1 && r.orphaned == 0, "float -> int keeps the wire (convertible)");
    CHECK(g.node(gv)->outputs[0].type == PinType::Int && g.wireCount() == 1, "pin retyped, wire kept");

    r = g.setPinType(gv, 0, false, PinType::String);
    CHECK(r.ok && r.orphaned == 1 && r.kept == 0, "int -> string orphans the wire");
    CHECK(g.node(gv)->outputs.size() == 2 && g.node(gv)->outputs[1].orphaned, "orphan pin appended");
    CHECK(g.node(gv)->outputs[1].type == PinType::Int && g.node(gv)->outputs[1].name == "value", "orphan keeps old pin");
    CHECK(g.wireCount() == 1 && g.wires()[0].sourcePin == 1, "wire moved to the orphan pin");
    CHECK(!r.messages.empty() && r.messages[0].find("incompatible") != std::string::npos, "report explains why");
    CHECK(g.orphanedPins().size() == 1, "orphaned pin listed");
    CHECK(!g.canLink(gv, 1, -1, a, 1, -1).empty(), "orphan pin takes no new wires");

    // Execution ignores orphaned pins.
    FlowExecutor ex;
    FlowContext ctx = quiet();
    ctx.blackboard.setInt("hp", 9);
    g.node(a)->inputs[0].floatValue = 1;
    g.node(a)->inputs[1].floatValue = 1;
    CHECK(ex.execute(g, ctx), "graph with orphan runs");
    CHECK(near(g.node(a)->outputs[0].floatValue, 2.0f), "orphan wire carries no value");

    // Orphan survives save/load.
    std::string json = g.serialize();
    CHECK(json.find("\"orphaned\":true") != std::string::npos, "orphan saved");
    FlowGraph h;
    CHECK(h.deserialize(json) && h.wireCount() == 1 && h.node(gv)->outputs[1].orphaned, "orphan + wire reloaded");

    // Retyping back heals the orphan (Unreal: link restored when the pin returns).
    r = g.setPinType(gv, 0, false, PinType::Float);
    CHECK(r.ok && r.healed == 1 && r.orphaned == 0, "orphan healed when the type fits again");
    CHECK(g.node(gv)->outputs.size() == 1 && g.wires()[0].sourcePin == 0, "orphan pin gone, wire back on real pin");
    CHECK(g.orphanedPins().empty(), "no orphans left");

    // Orphaned input pins work the same way.
    int sv = setVar(g, "x", PinType::Float);
    g.addWire(a, 0, sv, 2);
    r = g.setPinType(sv, 2, true, PinType::Bool);
    CHECK(r.orphaned == 1 && g.node(sv)->inputs.back().orphaned, "input orphan");
    CHECK(!g.setPinType(sv, 3, true, PinType::Float).ok, "cannot retype an orphan pin");
    CHECK(!g.setPinType(99, 0, true, PinType::Float).ok, "bad node");

    // keepOrphans = false drops wires and notifies the far end.
    FlowGraph d;
    int src = add<GetVarNode>(d, "v", PinType::Float);
    int dc = add<DiscCounter>(d);
    d.addWire(src, 0, dc, 0);
    FlowGraph::ReconstructOptions o;
    o.keepOrphans = false;
    r = d.setPinType(src, 0, false, PinType::String, o);
    CHECK(r.dropped == 1 && d.wireCount() == 0, "wire dropped when orphans disabled");
    CHECK(static_cast<DiscCounter*>(d.node(dc))->disconnects == 1, "far end notified of dropped wire");
}

static void testReconstructDefaultsAndMatching() {
    FlowGraph g;
    int rc = add<ReconCounter>(g);
    int a1 = add<AddNode>(g), a2 = add<AddNode>(g), sink = add<AddNode>(g);
    g.node(a1)->inputs[0].floatValue = 10;
    g.node(a2)->inputs[0].floatValue = 3;
    g.addWire(a1, 0, rc, 0);   // a <- 10
    g.addWire(a2, 0, rc, 1);   // b <- 3
    g.addWire(rc, 0, sink, 0);
    // New layout swaps a/b: wires follow the NAMES.
    std::vector<FlowPin> ins{pin("b", PinType::Float), pin("a", PinType::Float)};
    std::vector<FlowPin> outs{pin("r", PinType::Float)};
    auto r = g.reconstructNode(rc, ins, outs);
    CHECK(r.ok && r.kept == 3, "all wires kept by name");
    bool aOk = false, bOk = false;
    for (const auto& w : g.wires()) {
        if (w.targetNode == rc && w.sourceNode == a1) aOk = w.targetPin == 1;
        if (w.targetNode == rc && w.sourceNode == a2) bOk = w.targetPin == 0;
    }
    CHECK(aOk && bOk, "wire indices follow the renamed layout");
    CHECK(static_cast<ReconCounter*>(g.node(rc))->reconstructed == 1, "onReconstructed hook");

    // By position: indices stay even when names change.
    std::vector<FlowPin> ins2{pin("p", PinType::Float), pin("q", PinType::Float)};
    FlowGraph::ReconstructOptions byPos;
    byPos.byPosition = true;
    r = g.reconstructNode(rc, ins2, outs, byPos);
    CHECK(r.ok && r.kept == 3 && g.node(rc)->inputs[0].name == "p", "positional rewire");

    // Defaults carried over (converted).
    FlowGraph d;
    int n = add<ReconCounter>(d);
    d.node(n)->inputs[0].floatValue = 2.75f;
    std::vector<FlowPin> di{pin("a", PinType::Int), pin("b", PinType::Float)};
    d.reconstructNode(n, di, outs);
    CHECK(d.node(n)->inputs[0].intValue == 2, "float default converted to int");
    FlowGraph v;
    int sv = setVar(v, "p", PinType::Vec3);
    v.node(sv)->inputs[2].vec3Value = Vec3(1, 2, 3);
    v.setPinType(sv, 2, true, PinType::Vec4);
    const FlowPin& p4 = v.node(sv)->inputs[2];
    CHECK(p4.type == PinType::Vec4 && near(p4.vec4Value.x, 1) && near(p4.vec4Value.z, 3), "vec3 default widened to vec4");
    FlowGraph::ReconstructOptions noDef;
    noDef.keepDefaults = false;
    v.node(sv)->inputs[1].stringValue = "keep?";
    std::vector<FlowPin> fresh = v.node(sv)->inputs;
    fresh[1].stringValue = "";
    v.reconstructNode(sv, fresh, v.node(sv)->outputs, noDef);
    CHECK(v.node(sv)->inputs[1].stringValue.empty(), "keepDefaults=false uses the new defaults");

    // Node veto hooks are honoured while rewiring.
    FlowGraph vg;
    int ti = add<ToIntNode>(vg);
    int ve = add<VetoNode>(vg);
    int gvf = add<GetVarNode>(vg, "f", PinType::Float);
    vg.addWire(gvf, 0, ve, 0);
    CHECK(vg.wireCount() == 1, "veto setup");
    r = vg.setPinType(gvf, 0, false, PinType::Int);
    CHECK(r.orphaned == 1, "vetoed connection becomes an orphan");
    (void)ti;

    // Re-entrancy guard.
    FlowGraph rg;
    int s = add<GetVarNode>(rg, "v", PinType::Float);
    int dc = add<DiscCounter>(rg);
    rg.addWire(s, 0, dc, 0);
    auto* dcn = static_cast<DiscCounter*>(rg.node(dc));
    dcn->graph = &rg;
    dcn->reenter = true;
    FlowGraph::ReconstructOptions drop;
    drop.keepOrphans = false;
    r = rg.setPinType(s, 0, false, PinType::String, drop);
    CHECK(r.ok && !dcn->inner.ok, "nested reconstruct refused while one is running");
    CHECK(!dcn->inner.messages.empty() && dcn->inner.messages[0].find("progress") != std::string::npos,
          "re-entrancy message");
    CHECK(!rg.isReconstructing(), "flag cleared afterwards");
}

static void testReconstructSplitAndExec() {
    // Split restore: same composite type keeps the split and component wires.
    FlowGraph g;
    int sv = setVar(g, "p", PinType::Vec3);
    int ax = add<AddNode>(g), ay = add<AddNode>(g), az = add<AddNode>(g);
    g.splitPin(sv, 2, true);
    g.addComponentWire(ax, 0, -1, sv, 2, 0);
    g.addComponentWire(ay, 0, -1, sv, 2, 1);
    g.addComponentWire(az, 0, -1, sv, 2, 2);
    auto r = g.reconstructNode(sv);
    CHECK(r.ok && r.kept == 3 && r.splitRestored == 1, "reconstruct keeps split + component wires");
    CHECK(g.node(sv)->inputs[2].split, "still split");
    // Vec3 -> Vec2: x and y survive on the re-split pin, z is orphaned.
    r = g.setPinType(sv, 2, true, PinType::Vec2);
    CHECK(r.kept == 2 && r.orphaned == 1, "vec3->vec2: x,y kept; z orphaned");
    CHECK(g.node(sv)->inputs[2].split && g.node(sv)->inputs.back().orphaned, "re-split vec2 + orphan vec3");
    // -> Float: nothing composite left.
    r = g.setPinType(sv, 2, true, PinType::Float);
    CHECK(r.kept == 0 && r.orphaned == 3 && r.splitRestored == 0, "float: x,y orphaned now, z stays orphaned");
    CHECK(!g.node(sv)->inputs[2].split, "float pin not split");

    // Exec pins: an orphaned exec output no longer fires.
    FlowGraph e;
    int ev = add<EventNode>(e, "Go");
    int seq = add<ExecSequenceNode>(e, 2);
    int p0 = add<ExecPrintNode>(e), p1 = add<ExecPrintNode>(e);
    e.node(p0)->inputs[1].stringValue = "zero";
    e.node(p1)->inputs[1].stringValue = "one";
    e.addWire(ev, 0, seq, 0);
    e.addWire(seq, 0, p0, 0);
    e.addWire(seq, 1, p1, 0);
    std::vector<FlowPin> ins = e.node(seq)->inputs;
    std::vector<FlowPin> outs{e.node(seq)->outputs[0], e.node(seq)->outputs[2]};  // drop "then 1"
    r = e.reconstructNode(seq, ins, outs);
    CHECK(r.orphaned == 1 && r.kept == 2, "removed exec output orphaned");
    CHECK(e.node(seq)->execOutputCount() == 1, "orphan exec pin not counted");
    FlowExecutor ex;
    FlowContext ctx = quiet();
    // ExecSequence uses its step count; give it 1 now.
    CHECK(ex.fireEvent(e, ctx, "Go"), "runs with orphan exec");
    bool printedOne = false;
    for (const auto& l : ctx.log) if (l == "one") printedOne = true;
    CHECK(!printedOne, "orphaned exec branch does not run");
    CHECK(e.pruneOrphanedPins(seq) == 0, "wired orphan not pruned");
    e.removeWire(seq, 2, p1, 0);
    CHECK(e.pruneOrphanedPins(seq) == 1, "unwired orphan pruned");
    CHECK(e.node(seq)->outputs.size() == 2, "pin list back to live pins");
}

static void testRefreshPlaceholder() {
    const char* doc = R"({"version":2,"nodes":[
      {"id":7,"type":"Add","label":"Add","inputs":[{"name":"a","type":"float","value":4},{"name":"b","type":"float","value":5}],"outputs":[{"name":"result","type":"float"}]},
      {"id":9,"type":"FutureScale","label":"Scale it","pos":[30,40],"inputs":[{"name":"in","type":"float"},{"name":"factor","type":"float","value":3}],"outputs":[{"name":"out","type":"float"}]},
      {"id":11,"type":"Add","label":"Sink","inputs":[{"name":"a","type":"float"},{"name":"b","type":"float"}],"outputs":[{"name":"result","type":"float"}]}],
      "wires":[{"sourceNode":0,"sourcePin":0,"targetNode":1,"targetPin":0},{"sourceNode":1,"sourcePin":0,"targetNode":2,"targetPin":0}]})";
    FlowGraph g;
    CHECK(g.deserialize(doc), "doc with unknown type loads");
    CHECK(g.upgradePlaceholderNodes() == 0, "nothing to upgrade yet");
    CHECK(!g.refreshNode(1).ok, "refresh of unknown type fails");
    CHECK(g.wireCount() == 2, "wires intact after failed refresh");

    struct FutureScale : FlowNode {
        FutureScale() {
            type = "FutureScale";
            label = "Future Scale";
            inputs.push_back({"in", PinType::Float});
            inputs.push_back({"factor", PinType::Float});
            inputs[1].floatValue = 1;
            outputs.push_back({"out", PinType::Float});
        }
        void execute(FlowContext&) override { outputs[0].floatValue = inputs[0].floatValue * inputs[1].floatValue; }
    };
    registerFlowNodeType("FutureScale", [] { return std::make_unique<FutureScale>(); });
    CHECK(g.upgradePlaceholderNodes() == 1, "placeholder upgraded once its type exists");
    FlowNode* n = g.node(1);
    CHECK(dynamic_cast<FutureScale*>(n) != nullptr, "node object replaced");
    CHECK(n->id == 9 && n->label == "Scale it" && near(n->position.x, 30), "id/label/position kept");
    CHECK(near(n->inputs[1].floatValue, 3), "saved default kept over the type default");
    CHECK(g.wireCount() == 2, "wires kept through upgrade");
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.execute(g, ctx) && near(g.node(2)->outputs[0].floatValue, 27.0f), "upgraded node computes (4+5)*3");
    CHECK(g.upgradePlaceholderNodes() == 0, "upgrade idempotent");
    flowNodeRegistry().erase("FutureScale");
}

static void testTopology() {
    // Pre-existing executor bug found while porting: two wires from the same
    // node into one node (x * x) counted twice in the in-degree but once in
    // the adjacency set, so FlowExecutor::execute reported a cycle.
    FlowGraph g;
    int a = add<AddNode>(g);
    int m = add<MultiplyNode>(g);
    g.node(a)->inputs[0].floatValue = 3;
    g.addWire(a, 0, m, 0);
    g.addWire(a, 0, m, 1);
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(!ex.hasCycle(g), "x*x through two wires is not a cycle");
    CHECK(ex.execute(g, ctx) && near(g.node(m)->outputs[0].floatValue, 9.0f), "x*x evaluates to 9");

    // An orphaned wire carries nothing and cannot close a cycle.
    FlowGraph c;
    int p = add<GetVarNode>(c, "v", PinType::Float);
    int q = add<AddNode>(c);
    c.addWire(p, 0, q, 0);
    c.setPinType(p, 0, false, PinType::String);  // p.value -> q.a becomes orphaned
    // Make a live wire q -> p (GetVar's "name" is a string; use a new float input).
    c.insertInputPin(p, pin("extra", PinType::Float));
    c.addWire(q, 0, p, 1);
    CHECK(c.wireCount() == 2 && !ex.hasCycle(c), "orphan wire does not create a cycle");
    // When it heals, the loop is real again.
    c.setPinType(p, 0, false, PinType::Float);
    CHECK(ex.hasCycle(c), "healed wire restores the real cycle");
}

// ============================================================================
// 3. Function graphs
// ============================================================================
// Double(x) -> result = x * 2
static FlowFunction* makeDouble(FlowGraph& g, bool pure = false) {
    FlowFunction* fn = g.addFunction("Double", {pin("x", PinType::Float)}, {pin("result", PinType::Float)}, pure);
    if (!fn) return nullptr;
    FlowGraph& b = fn->graph;
    int entry = fn->entryNode();
    int res = fn->resultNodes()[0];
    int m = b.addNode(std::make_unique<MultiplyNode>());
    b.node(m)->inputs[1].floatValue = 2;
    b.addWire(entry, 1, m, 0);
    b.addWire(m, 0, res, 1);
    return fn;
}

static void testFunctionBasics() {
    FlowGraph g;
    FlowFunction* fn = makeDouble(g);
    CHECK(fn != nullptr, "addFunction");
    CHECK(g.findFunction("Double") == fn && g.functions().size() == 1, "findFunction");
    CHECK(g.addFunction("Double") == nullptr, "duplicate name refused");
    CHECK(g.addFunction("") == nullptr, "empty name refused");
    CHECK(g.addFunction("Bad", {pin("exec", PinType::Float)}) == nullptr, "reserved param name refused");
    CHECK(g.addFunction("Bad", {pin("a", PinType::Float), pin("a", PinType::Int)}) == nullptr, "duplicate params refused");
    CHECK(g.addFunction("Bad", {pin("a", PinType::Exec)}) == nullptr, "exec param refused");
    CHECK(fn->entryNode() >= 0 && fn->resultNodes().size() == 1, "body has entry + result");
    const FlowNode* en = fn->graph.node(fn->entryNode());
    CHECK(en->outputs.size() == 2 && en->outputs[0].type == PinType::Exec && en->outputs[1].name == "x", "entry pins");
    const FlowNode* rn = fn->graph.node(fn->resultNodes()[0]);
    CHECK(rn->inputs.size() == 2 && rn->inputs[1].name == "result", "result pins");

    // Event -> Double(21) -> SetVar out = result
    int ev = add<EventNode>(g, "Start");
    int call = g.addFunctionCall("Double");
    CHECK(call >= 0 && g.addFunctionCall("Nope") == -1, "addFunctionCall");
    const FlowNode* cn = g.node(call);
    CHECK(cn->inputs.size() == 2 && cn->outputs.size() == 2 && cn->inputs[1].name == "x" && cn->outputs[1].name == "result",
          "call node pins");
    g.node(call)->inputs[1].floatValue = 21;
    int sv = setVar(g, "out");
    g.addWire(ev, 0, call, 0);
    g.addWire(call, 0, sv, 0);
    g.addWire(call, 1, sv, 2);
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.fireEvent(g, ctx, "Start"), "event calling a function runs");
    CHECK(near(ctx.blackboard.getFloat("out"), 42.0f), "Double(21) = 42");
    CHECK(fn->callCount == 1, "call counted");
    CHECK(g.functionCallCount("Double") == 1, "functionCallCount");
    CHECK(g.validateFunctions().empty(), "valid graph validates clean");

    // Called again and again: chain three calls 1 -> 2 -> 4 -> 8.
    FlowGraph c;
    makeDouble(c);
    int ev2 = add<EventNode>(c, "Start");
    int c1 = c.addFunctionCall("Double"), c2 = c.addFunctionCall("Double"), c3 = c.addFunctionCall("Double");
    c.node(c1)->inputs[1].floatValue = 1;
    int sv2 = setVar(c, "out");
    c.addWire(ev2, 0, c1, 0);
    c.addWire(c1, 0, c2, 0);
    c.addWire(c2, 0, c3, 0);
    c.addWire(c3, 0, sv2, 0);
    c.addWire(c1, 1, c2, 1);
    c.addWire(c2, 1, c3, 1);
    c.addWire(c3, 1, sv2, 2);
    ctx = quiet();
    CHECK(ex.fireEvent(c, ctx, "Start") && near(ctx.blackboard.getFloat("out"), 8.0f), "three chained calls = 8");
    CHECK(c.findFunction("Double")->callCount == 3, "three calls counted");
    ctx = quiet();
    ex.fireEvent(c, ctx, "Start");
    CHECK(near(ctx.blackboard.getFloat("out"), 8.0f), "second run identical (fresh frames)");

    // Unwired parameter uses the declared default.
    FlowGraph dg;
    FlowFunction* dfn = makeDouble(dg);
    dfn->params[0].floatValue = 5;
    int ev3 = add<EventNode>(dg, "Start");
    int c4 = dg.addFunctionCall("Double");
    dg.node(c4)->inputs.pop_back();  // stale call node without the x pin
    int sv3 = setVar(dg, "out");
    dg.addWire(ev3, 0, c4, 0);
    dg.addWire(c4, 0, sv3, 0);
    dg.addWire(c4, 1, sv3, 2);
    ctx = quiet();
    CHECK(ex.fireEvent(dg, ctx, "Start") && near(ctx.blackboard.getFloat("out"), 10.0f), "missing arg uses param default");
}

static void testPureAndNested() {
    FlowGraph g;
    makeDouble(g);
    // Quad(x) = Double(Double(x)) — a function calling another function.
    FlowFunction* q = g.addFunction("Quad", {pin("x", PinType::Float)}, {pin("result", PinType::Float)}, true);
    CHECK(q && q->pure, "pure function");
    {
        FlowGraph& b = q->graph;
        int entry = q->entryNode(), res = q->resultNodes()[0];
        b.removeWire(entry, 0, res, 0);
        auto mk = [&] {
            auto n = std::make_unique<CallFunctionNode>("Double");
            std::vector<FlowPin> i, o;
            n->allocatePins(g, i, o);
            n->inputs = i;
            n->outputs = o;
            return b.addNode(std::move(n));
        };
        int d1 = mk(), d2 = mk();
        b.addWire(entry, 0, d1, 0);
        b.addWire(d1, 0, d2, 0);
        b.addWire(d2, 0, res, 0);
        b.addWire(entry, 1, d1, 1);
        b.addWire(d1, 1, d2, 1);
        b.addWire(d2, 1, res, 1);
    }
    int call = g.addFunctionCall("Quad");
    CHECK(g.node(call)->inputs.size() == 1 && g.node(call)->outputs.size() == 1, "pure call has no exec pins");
    CHECK(!g.node(call)->isExecNode(), "pure call is a data node");
    int a = add<AddNode>(g);
    g.node(a)->inputs[0].floatValue = 1;
    g.node(a)->inputs[1].floatValue = 2;
    int ev = add<EventNode>(g, "Start");
    int sv = setVar(g, "out");
    g.addWire(a, 0, call, 0);
    g.addWire(call, 0, sv, 2);
    g.addWire(ev, 0, sv, 0);
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.fireEvent(g, ctx, "Start"), "pure nested call in exec graph");
    CHECK(near(ctx.blackboard.getFloat("out"), 12.0f), "Quad(1+2) = 12");

    // Data-flow executor path (FlowExecutor::execute) also resolves functions.
    FlowGraph d;
    makeDouble(d, true);
    int pc = d.addFunctionCall("Double");
    int len = add<AddNode>(d);
    d.node(pc)->inputs[0].floatValue = 4;
    d.addWire(pc, 0, len, 0);
    ctx = quiet();
    CHECK(ex.execute(d, ctx) && near(d.node(len)->outputs[0].floatValue, 8.0f), "pure call in a data graph");
    CHECK(ctx.functionLibrary == nullptr, "library scope restored after execute");
}

// factorial(n) = n <= 1 ? 1 : n * factorial(n - 1)
static FlowFunction* makeFactorial(FlowGraph& g) {
    FlowFunction* fn = g.addFunction("Factorial", {pin("n", PinType::Float)}, {pin("r", PinType::Float, 1)});
    FlowGraph& b = fn->graph;
    int entry = fn->entryNode();
    int res1 = fn->resultNodes()[0];
    b.removeWire(entry, 0, res1, 0);
    int br = b.addNode(std::make_unique<ExecBranchNode>());
    int cmp = b.addNode(std::make_unique<CompareNode>());
    b.node(cmp)->inputs[1].floatValue = 1;
    b.node(cmp)->inputs[2].stringValue = "<=";
    b.addWire(entry, 1, cmp, 0);
    b.addWire(cmp, 0, br, 1);
    b.addWire(entry, 0, br, 0);
    b.node(res1)->inputs[1].floatValue = 1;
    b.addWire(br, 0, res1, 0);                    // true -> return 1
    auto call = std::make_unique<CallFunctionNode>("Factorial");
    std::vector<FlowPin> i, o;
    call->allocatePins(g, i, o);
    call->inputs = i;
    call->outputs = o;
    int c = b.addNode(std::move(call));
    int dec = b.addNode(std::make_unique<AddNode>());
    b.node(dec)->inputs[1].floatValue = -1;
    b.addWire(entry, 1, dec, 0);
    b.addWire(dec, 0, c, 1);
    b.addWire(br, 1, c, 0);                       // false -> recurse
    auto res2n = std::make_unique<FunctionResultNode>("Factorial");
    res2n->allocatePins(g, i, o);
    res2n->inputs = i;
    int res2 = b.addNode(std::move(res2n));
    int mul = b.addNode(std::make_unique<MultiplyNode>());
    b.addWire(entry, 1, mul, 0);
    b.addWire(c, 1, mul, 1);
    b.addWire(mul, 0, res2, 1);
    b.addWire(c, 0, res2, 0);
    return fn;
}

static float runFactorial(FlowGraph& g, float n, bool* ok = nullptr, std::string* err = nullptr) {
    FlowGraph root;
    (void)root;
    int call = -1, sv = -1, ev = -1;
    for (int i = 0; i < g.nodeCount(); ++i) {
        if (g.node(i)->type == "CallFunction") call = i;
        if (g.node(i)->type == "SetVar") sv = i;
        if (g.node(i)->type == "Event") ev = i;
    }
    if (call < 0) {
        ev = add<EventNode>(g, "Start");
        call = g.addFunctionCall("Factorial");
        sv = setVar(g, "out");
        g.addWire(ev, 0, call, 0);
        g.addWire(call, 0, sv, 0);
        g.addWire(call, 1, sv, 2);
    }
    g.node(call)->inputs[1].floatValue = n;
    FlowExecutor ex;
    FlowContext ctx = quiet();
    bool r = ex.fireEvent(g, ctx, "Start");
    if (ok) *ok = r;
    if (err) *err = ex.lastError();
    return ctx.blackboard.getFloat("out");
}

static void testRecursion() {
    FlowGraph g;
    FlowFunction* fn = makeFactorial(g);
    CHECK(g.validateFunctions().empty(), "factorial validates");
    bool ok = false;
    CHECK(near(runFactorial(g, 5, &ok), 120.0f) && ok, "factorial(5) = 120 by recursion");
    CHECK(fn->frames.size() == 5, "one frame per recursion depth");
    CHECK(near(runFactorial(g, 1), 1.0f), "factorial(1) = 1 (base case)");
    CHECK(near(runFactorial(g, 10), 3628800.0f), "factorial(10)");
    CHECK(fn->frames.size() == 10, "frames grow with depth and are reused");

    // Depth guard: factorial(100) with the default limit of 64 fails cleanly.
    std::string err;
    runFactorial(g, 100, &ok, &err);
    CHECK(!ok, "runaway recursion stops");
    CHECK(err.find("depth limit") != std::string::npos, "depth limit error");
    CHECK(err.find("in function 'Factorial'") != std::string::npos, "error names the function");
    // Executor still usable afterwards.
    CHECK(near(runFactorial(g, 4, &ok), 24.0f) && ok, "works after a failed run");

    // Editing the body invalidates frames: base case now returns 2.
    int res1 = fn->resultNodes()[0];
    fn->graph.node(res1)->inputs[1].floatValue = 2;   // pin edit (no structural change)
    CHECK(near(runFactorial(g, 3), 12.0f), "pin-default edit inside the body is picked up (3*2*2)");
}

static void testLocalsEventsLatent() {
    // Locals are per call; graph variables are shared.
    FlowGraph g;
    FlowFunction* fn = g.addFunction("Bump", {}, {pin("r", PinType::Float)});
    fn->declareLocal("tmp", pin("tmp", PinType::Float, 100));
    {
        FlowGraph& b = fn->graph;
        int entry = fn->entryNode(), res = fn->resultNodes()[0];
        b.removeWire(entry, 0, res, 0);
        int get = b.addNode(std::make_unique<GetVarNode>("tmp", PinType::Float));
        int add1 = b.addNode(std::make_unique<AddNode>());
        b.node(add1)->inputs[1].floatValue = 1;
        int st = b.addNode(std::make_unique<SetVarNode>("score", PinType::Float));
        b.addWire(get, 0, add1, 0);
        b.addWire(add1, 0, st, 2);
        b.addWire(add1, 0, res, 1);
        b.addWire(entry, 0, st, 0);
        b.addWire(st, 0, res, 0);
    }
    int ev = add<EventNode>(g, "Start");
    int call = g.addFunctionCall("Bump");
    int sv = setVar(g, "out");
    g.addWire(ev, 0, call, 0);
    g.addWire(call, 0, sv, 0);
    g.addWire(call, 1, sv, 2);
    FlowExecutor ex;
    FlowContext ctx = quiet();
    ctx.blackboard.setFloat("tmp", -5);
    CHECK(ex.fireEvent(g, ctx, "Start"), "locals run");
    CHECK(near(ctx.blackboard.getFloat("out"), 101.0f), "local default 100 visible inside the call");
    CHECK(near(ctx.blackboard.getFloat("tmp"), -5.0f), "outer 'tmp' restored after the call");
    CHECK(near(ctx.blackboard.getFloat("score"), 101.0f), "graph variable written by the function persists");
    FlowContext ctx2 = quiet();
    ex.fireEvent(g, ctx2, "Start");
    CHECK(!ctx2.blackboard.has("tmp"), "local removed when it did not exist before");

    // EmitEvent inside a function reaches the outer graph.
    FlowGraph e;
    FlowFunction* pf = e.addFunction("Ping");
    {
        FlowGraph& b = pf->graph;
        int entry = pf->entryNode(), res = pf->resultNodes()[0];
        b.removeWire(entry, 0, res, 0);
        int em = b.addNode(std::make_unique<EmitEventNode>());
        b.node(em)->inputs[1].stringValue = "Pong";
        b.node(em)->inputs[2].floatValue = 7;
        b.addWire(entry, 0, em, 0);
        b.addWire(em, 0, res, 0);
    }
    int start = add<EventNode>(e, "Start");
    int pc = e.addFunctionCall("Ping");
    e.addWire(start, 0, pc, 0);
    int pong = add<EventNode>(e, "Pong");
    int psv = setVar(e, "pong");
    e.addWire(pong, 0, psv, 0);
    e.addWire(pong, 2, psv, 2);
    ctx = quiet();
    CHECK(ex.fireEvent(e, ctx, "Start"), "function emitting an event");
    CHECK(near(ctx.blackboard.getFloat("pong"), 7.0f), "outer handler ran with the payload");

    // Latent nodes are refused inside functions.
    FlowGraph l;
    FlowFunction* lf = l.addFunction("Wait");
    {
        FlowGraph& b = lf->graph;
        int entry = lf->entryNode(), res = lf->resultNodes()[0];
        b.removeWire(entry, 0, res, 0);
        int d = b.addNode(std::make_unique<ExecDelayNode>());
        b.node(d)->inputs[1].floatValue = 1;
        b.addWire(entry, 0, d, 0);
        b.addWire(d, 0, res, 0);
    }
    auto errs = l.validateFunctions();
    CHECK(!errs.empty() && errs[0].find("latent") != std::string::npos, "validate flags latent node");
    int ls = add<EventNode>(l, "Start");
    int lc = l.addFunctionCall("Wait");
    l.addWire(ls, 0, lc, 0);
    ctx = quiet();
    CHECK(!ex.fireEvent(l, ctx, "Start"), "latent function call fails");
    CHECK(ex.lastError().find("latent") != std::string::npos, "latent error message");
    CHECK(ex.pendingLatentCount() == 0, "no latent action leaked to the caller");

    // Breakpoints inside a body do not pause the caller.
    FlowGraph bp;
    FlowFunction* bf = makeDouble(bp);
    bf->graph.node(bf->resultNodes()[0])->breakpoint = FlowNode::Breakpoint::Enabled;
    int bs = add<EventNode>(bp, "Start");
    int bc = bp.addFunctionCall("Double");
    bp.node(bc)->inputs[1].floatValue = 3;
    int bsv = setVar(bp, "out");
    bp.addWire(bs, 0, bc, 0);
    bp.addWire(bc, 0, bsv, 0);
    bp.addWire(bc, 1, bsv, 2);
    ctx = quiet();
    CHECK(ex.fireEvent(bp, ctx, "Start") && !ex.isPaused(), "body breakpoint ignored");
    CHECK(near(ctx.blackboard.getFloat("out"), 6.0f), "call completed");

    // Errors inside a body propagate with the function name.
    FlowGraph er;
    FlowFunction* ef = er.addFunction("Outer");
    {
        FlowGraph& b = ef->graph;
        int entry = ef->entryNode(), res = ef->resultNodes()[0];
        b.removeWire(entry, 0, res, 0);
        int c = b.addNode(std::make_unique<CallFunctionNode>("Missing"));
        b.addWire(entry, 0, c, 0);
    }
    int es = add<EventNode>(er, "Start");
    int ec = er.addFunctionCall("Outer");
    er.addWire(es, 0, ec, 0);
    ctx = quiet();
    CHECK(!ex.fireEvent(er, ctx, "Start"), "unknown nested call fails");
    CHECK(ex.lastError().find("in function 'Outer'") != std::string::npos &&
              ex.lastError().find("unknown function 'Missing'") != std::string::npos,
          "nested error chain");
    auto verr = er.validateFunctions();
    CHECK(!verr.empty() && verr[0].find("Missing") != std::string::npos, "validate flags unknown call");

    // Calling outside a run.
    CallFunctionNode lone("Double");
    FlowContext bare = quiet();
    lone.execute(bare);
    CHECK(bare.error.find("outside") != std::string::npos, "call without a library reports an error");
}

static void testSignatureChanges() {
    FlowGraph g;
    FlowFunction* fn = makeDouble(g);
    int ev = add<EventNode>(g, "Start");
    int call = g.addFunctionCall("Double");
    int src = add<AddNode>(g);
    g.node(src)->inputs[0].floatValue = 5;
    int sv = setVar(g, "out");
    g.addWire(ev, 0, call, 0);
    g.addWire(src, 0, call, 1);
    g.addWire(call, 0, sv, 0);
    g.addWire(call, 1, sv, 2);

    // Add a parameter in front: wires follow names, new pins appear everywhere.
    auto r = g.setFunctionSignature("Double", {pin("scale", PinType::Float, 3), pin("x", PinType::Float)},
                                    {pin("result", PinType::Float)});
    CHECK(r.ok && r.orphaned == 0, "adding a parameter keeps every wire");
    const FlowNode* cn = g.node(call);
    CHECK(cn->inputs.size() == 3 && cn->inputs[1].name == "scale" && cn->inputs[2].name == "x", "call node rebuilt");
    CHECK(countWires(g, call, 2, true) == 1 && countWires(g, call, 1, true) == 0, "x wire moved to its new index");
    const FlowNode* en = fn->graph.node(fn->entryNode());
    CHECK(en->outputs.size() == 3 && en->outputs[1].name == "scale", "entry rebuilt");
    FlowExecutor ex;
    FlowContext ctx = quiet();
    CHECK(ex.fireEvent(g, ctx, "Start") && near(ctx.blackboard.getFloat("out"), 10.0f), "still Double(5) = 10");

    // Change the return type: the float consumer can no longer take it.
    r = g.setFunctionSignature("Double", {pin("scale", PinType::Float, 3), pin("x", PinType::Float)},
                               {pin("result", PinType::String)});
    CHECK(r.ok && r.orphaned >= 2, "string return orphans float consumers (call + body)");
    CHECK(!g.orphanedPins().empty(), "call node shows orphan");
    CHECK(!g.validateFunctions().empty(), "validation reports orphans");
    // Back to float: orphans heal.
    r = g.setFunctionSignature("Double", {pin("scale", PinType::Float, 3), pin("x", PinType::Float)},
                               {pin("result", PinType::Float)});
    CHECK(r.ok && r.healed >= 2, "orphans heal when the type returns");
    CHECK(g.orphanedPins().empty() && fn->graph.orphanedPins().empty(), "no orphans after heal");
    ctx = quiet();
    CHECK(ex.fireEvent(g, ctx, "Start") && near(ctx.blackboard.getFloat("out"), 10.0f), "runs after heal");

    // Remove the wired parameter: orphans on the call node and in the body.
    r = g.setFunctionSignature("Double", {pin("scale", PinType::Float)}, {pin("result", PinType::Float)});
    CHECK(r.orphaned == 2, "removed parameter: caller wire + body wire orphaned");
    CHECK(!g.setFunctionSignature("Double", {pin("then", PinType::Float)}, {}).ok, "reserved name refused");
    CHECK(!g.setFunctionSignature("Nope", {}, {}).ok, "unknown function refused");
    r = g.setFunctionSignature("Double", {pin("x", PinType::Float)}, {pin("result", PinType::Float)});
    CHECK(r.healed == 2, "parameter back: both heal");

    // Pure toggle removes / restores exec pins (exec wires orphan / heal).
    r = g.setFunctionPure("Double", true);
    CHECK(r.ok && r.orphaned == 2 && !g.node(call)->isExecNode(), "pure: exec wires orphaned, data node");
    CHECK(g.findFunction("Double")->params.size() == 1, "pure toggle keeps the signature (no aliasing)");
    r = g.setFunctionPure("Double", false);
    CHECK(r.ok && r.healed == 2 && g.node(call)->isExecNode(), "impure again: exec wires healed");
    ctx = quiet();
    CHECK(ex.fireEvent(g, ctx, "Start") && near(ctx.blackboard.getFloat("out"), 10.0f), "runs after pure round trip");

    // Rename.
    CHECK(g.renameFunction("Double", "Twice"), "rename");
    CHECK(!g.findFunction("Double") && g.findFunction("Twice"), "renamed in table");
    CHECK(g.node(call)->label == "Twice" && flow_fn_detail::functionOf(*g.node(call)) == "Twice", "call node renamed");
    ctx = quiet();
    CHECK(ex.fireEvent(g, ctx, "Start") && near(ctx.blackboard.getFloat("out"), 10.0f), "runs after rename");
    g.addFunction("Other");
    CHECK(!g.renameFunction("Twice", "Other"), "rename onto existing refused");
    CHECK(g.functionNames().size() == 2, "function names");

    // Remove: keep call nodes -> runtime error; remove call nodes -> gone.
    CHECK(g.removeFunction("Other"), "remove unused");
    FlowGraph k;
    makeDouble(k);
    int ks = add<EventNode>(k, "Start");
    int kc = k.addFunctionCall("Double");
    k.addWire(ks, 0, kc, 0);
    CHECK(k.removeFunction("Double", false) && k.nodeCount() == 2, "remove keeping call nodes");
    ctx = quiet();
    CHECK(!ex.fireEvent(k, ctx, "Start") && ex.lastError().find("unknown function") != std::string::npos,
          "dangling call reports unknown function");
    int before = g.nodeCount();
    CHECK(g.removeFunction("Twice") && g.nodeCount() == before - 1, "remove deletes call nodes");
    CHECK(!g.removeFunction("Twice"), "remove twice fails");
}

static void testFunctionSerialize() {
    FlowGraph g;
    FlowFunction* fn = makeFactorial(g);
    fn->description = "n!";
    fn->declareLocal("acc", pin("acc", PinType::Int, 3));
    makeDouble(g, true);
    runFactorial(g, 3);  // adds the caller nodes
    std::string json = g.serialize();
    CHECK(json.find("\"version\":3") != std::string::npos, "functions save as version 3");
    CHECK(json.find("\"functions\"") != std::string::npos && json.find("\"Factorial\"") != std::string::npos,
          "functions section");
    FlowGraph h;
    CHECK(h.deserialize(json), "graph with functions loads");
    CHECK(h.functions().size() == 2, "both functions restored");
    const FlowFunction* hf = h.findFunction("Factorial");
    CHECK(hf && hf->description == "n!" && hf->locals.size() == 1 && hf->locals[0].value.intValue == 3,
          "description + locals restored");
    CHECK(h.findFunction("Double") && h.findFunction("Double")->pure, "pure flag restored");
    CHECK(hf && hf->graph.nodeCount() == fn->graph.nodeCount() && hf->graph.wireCount() == fn->graph.wireCount(),
          "body restored");
    bool ok = false;
    CHECK(near(runFactorial(h, 6, &ok), 720.0f) && ok, "loaded factorial(6) = 720");
    CHECK(h.serialize() == FlowGraph().serialize() ? false : true, "non-trivial");
    // Re-serializing is stable.
    FlowGraph h2;
    h2.deserialize(h.serialize());
    CHECK(h2.serialize() == h.serialize(), "round trip stable");
    // Duplicate / malformed function entries are skipped safely.
    FlowGraph m;
    CHECK(m.deserialize(R"({"version":3,"nodes":[],"wires":[],"functions":[{"name":"A","inputs":[],"outputs":[],"graph":{"nodes":[],"wires":[]}},{"name":"A"},{"nope":1},7]})"),
          "malformed functions tolerated");
    CHECK(m.functions().size() == 1, "duplicates skipped");
    CHECK(!m.validateFunctions().empty(), "function without entry flagged");
    // Clearing on reload.
    CHECK(h.deserialize(R"({"version":2,"nodes":[],"wires":[]})") && h.functions().empty(), "reload clears functions");
    // Node type list has the function nodes.
    auto names = flowNodeTypeNames();
    CHECK(std::find(names.begin(), names.end(), "CallFunction") != names.end() &&
              std::find(names.begin(), names.end(), "FunctionEntry") != names.end(),
          "function node types listed");
    CHECK(createFlowNode("FunctionResult") != nullptr, "createFlowNode(FunctionResult)");
}

int main() {
    testSplitBasics();
    testSplitOutputsAndTypes();
    testSplitExecAndSerialize();
    testSplitWgsl();
    testReconstructRetype();
    testReconstructDefaultsAndMatching();
    testReconstructSplitAndExec();
    testRefreshPlaceholder();
    testTopology();
    testFunctionBasics();
    testPureAndNested();
    testRecursion();
    testLocalsEventsLatent();
    testSignatureChanges();
    testFunctionSerialize();
    std::printf("flow_functions_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
