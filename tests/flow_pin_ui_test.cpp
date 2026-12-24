// FM Flow pin-level editor UI (engine/editor/FlowPinUI.h): split / orphaned
// pin layout, context actions with disabled reasons, undoable pin edits,
// port hot zones, bezier wires, link drag feedback, orphan markers.
#include <editor/FlowInspector.h>
#include <editor/FlowPinUI.h>

#include <cmath>
#include <cstdio>
#include <string>

using namespace fm;

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s (line %d)\n", m, __LINE__); } } while (0)

static bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }
static bool has(const std::string& s, const char* sub) { return s.find(sub) != std::string::npos; }

template <typename T>
static int add(FlowGraph& g, Vec2 pos) {
    auto n = std::make_unique<T>();
    n->position = pos;
    return g.addNode(std::move(n));
}

static const FlowPinAction* findAction(const std::vector<FlowPinAction>& acts, FlowPinActionKind k) {
    for (const auto& a : acts) if (a.kind == k) return &a;
    return nullptr;
}
static int countAction(const std::vector<FlowPinAction>& acts, FlowPinActionKind k) {
    int n = 0;
    for (const auto& a : acts) n += a.kind == k;
    return n;
}

static void testCapitalizeAndTypes() {
    CHECK(flowCapitalize("move_speed") == "Move Speed", "snake_case");
    CHECK(flowCapitalize("moveSpeed") == "Move Speed", "camelCase");
    CHECK(flowCapitalize("position.x") == "Position X", "dotted component");
    CHECK(flowCapitalize("HP") == "HP", "acronym kept");
    CHECK(flowCapitalize("a") == "A", "single letter");
    CHECK(std::string(flowPinFriendlyType(PinType::Int)) == "Integer", "friendly int");
    CHECK(std::string(flowPinFriendlyType(PinType::Vec3)) == "Vector3", "friendly vec3");
    CHECK(flowPinColor(PinType::Exec) == 0xFFFFFFFFu, "exec is white");
    CHECK(flowPinColor(PinType::Float) != flowPinColor(PinType::Int), "float/int differ");
}

static void testLayoutAndSplitRows() {
    FlowGraph g;
    int av = add<AddVectorNode>(g, Vec2(300, 0));
    FlowPinUI ui(g);
    FlowNodeLayout L = ui.layout(av);
    CHECK(L.inputs.size() == 2 && L.outputs.size() == 1 && L.rows == 2, "plain layout: 2 rows");
    CHECK(L.inputs[0].caption == "A" && L.inputs[0].row == 0 && L.inputs[1].row == 1, "input rows");
    CHECK(L.outputs[0].row == 0 && L.outputs[0].caption == "Result", "output row 0");
    CHECK(L.inputs[0].showsDefault && L.inputs[0].valueText == "(0, 0, 0)", "unwired input shows default");
    CHECK(!L.outputs[0].showsDefault, "outputs show no default");
    CHECK(has(L.inputs[0].tooltip, "Vector3") && has(L.inputs[0].tooltip, "Right click"), "tooltip: type + split hint");
    CHECK(L.inputs[0].shape == FlowPortShape::Data && L.inputs[0].color == flowPinColor(PinType::Vec3), "data port");
    CHECK(L.rowSlots.size() == 2 && L.rowSlots[0].first == 0 && L.rowSlots[0].second == 0 && L.rowSlots[1].second == -1,
          "rowSlots pairs sides");
    CHECK(near(L.rect.position.x, 300) && L.rect.size.x >= ui.style().minWidth, "rect at node position");
    CHECK(near(L.rect.size.y, ui.style().headerHeight + 2 * ui.style().rowHeight + ui.style().padding), "height = rows");

    // Split b: components flow down from b's row.
    CHECK(g.splitPin(av, 1, true), "split b");
    L = ui.layout(av);
    CHECK(L.inputs.size() == 4 && L.rows == 4, "split b -> 4 rows");
    CHECK(L.inputs[1].name == "b.x" && L.inputs[1].row == 1 && L.inputs[3].row == 3, "b.x..b.z rows 1..3");
    CHECK(L.inputs[2].component && L.inputs[2].type == PinType::Float && L.inputs[2].caption == "B Y", "component view");
    CHECK(has(L.inputs[2].tooltip, "component of Vector3"), "component tooltip");
    CHECK(L.outputs[0].row == 0, "other side not pushed");
    CHECK(g.recombinePin(av, 1, true), "recombine b");

    // Split a: b is pushed below a's components.
    CHECK(g.splitPin(av, 0, true), "split a");
    L = ui.layout(av);
    CHECK(L.inputs[0].row == 0 && L.inputs[2].row == 2 && L.inputs[3].name == "b" && L.inputs[3].row == 3,
          "later pin pushed below components");
    CHECK(L.rows == 4, "rows after split a");

    // Split output.
    FlowGraph g2;
    int gv = add<GetVec3Node>(g2, Vec2(0, 0));
    CHECK(g2.splitPin(gv, 0, false), "split output");
    FlowNodeLayout L2 = FlowPinUI(g2).layout(gv);
    CHECK(L2.outputs.size() == 3 && L2.outputs[2].row == 2 && L2.inputs[0].row == 0 && L2.rows == 3, "output split rows");
}

static void testPositionsAndHotzones() {
    FlowGraph g;
    int gv = add<GetVec3Node>(g, Vec2(0, 0));
    int av = add<AddVectorNode>(g, Vec2(300, 0));
    FlowPinUI ui(g);
    const FlowCanvasStyle& st = ui.style();
    const float row0 = st.headerHeight + st.rowHeight / 2;
    Vec2 pa = ui.pinPosition(av, 0, -1, true);
    CHECK(near(pa.x, 300) && near(pa.y, row0), "input port at left edge, row 0 centre");
    Vec2 pb = ui.pinPosition(av, 1, -1, true);
    CHECK(near(pb.y, row0 + st.rowHeight), "row 1 one row lower");
    Vec2 po = ui.pinPosition(gv, 0, -1, false);
    CHECK(near(po.x, ui.nodeRect(gv).size.x) && near(po.y, row0), "output port at right edge");
    CHECK(std::isnan(ui.pinPosition(av, 9, -1, true).x), "missing pin -> NaN");

    FlowPinHit h = ui.pinAt(Vec2(pa.x - 10, pa.y));
    CHECK(h.valid() && h.node == av && h.pin == 0 && h.input && h.comp == -1, "outer extent hits input");
    h = ui.pinAt(Vec2(pa.x + 7, pa.y + 5));
    CHECK(h.valid() && h.pin == 0, "inner extent hits");
    CHECK(!ui.pinAt(Vec2(pa.x + 9, pa.y)).valid(), "past inner extent misses");
    CHECK(!ui.pinAt(Vec2(pa.x - 13, pa.y)).valid(), "past outer extent misses");
    h = ui.pinAt(Vec2(po.x + 10, po.y));
    CHECK(h.valid() && h.node == gv && !h.input, "output outer extent is to the right");
    CHECK(!ui.pinAt(Vec2(po.x - 10, po.y)).valid(), "output inner extent is 8");
    h = ui.pinAt(Vec2(pb.x - 2, pb.y - st.rowHeight / 2 + 1));
    CHECK(h.valid() && h.pin == 1, "row boundary goes to the nearer port");

    // Split pins: the parent has no port, each component does.
    CHECK(g.splitPin(av, 1, true), "split b");
    Vec2 bz = ui.pinPosition(av, 1, 2, true);
    CHECK(near(bz.y, row0 + 3 * st.rowHeight), "b.z on row 3");
    h = ui.pinAt(Vec2(bz.x - 5, bz.y));
    CHECK(h.valid() && h.pin == 1 && h.comp == 2, "component hit");
    CHECK(near(ui.pinPosition(av, 1, -1, true).y, ui.pinPosition(av, 1, 0, true).y), "parent maps to first component");

    // A node drawn above covers the port.
    int cover = add<AddVectorNode>(g, Vec2(290, 10));
    (void)cover;
    h = ui.pinAt(Vec2(pa.x + 4, pa.y));
    CHECK(!(h.valid() && h.node == av), "covered port ignored");
    CHECK(ui.pinAt(Vec2(290 - 5, ui.pinPosition(cover, 0, -1, true).y)).node == cover, "top node's port wins");
}

static void testBezierAndWirePicking() {
    auto pts = FlowPinUI::connectionLine(Vec2(0, 0), Vec2(100, 100), 0.5f, 2);
    CHECK(pts.size() == 3, "segments + 1 points");
    CHECK(near(pts[0].x, 0) && near(pts[2].x, 100) && near(pts[2].y, 100), "endpoints exact");
    CHECK(near(pts[1].x, 50) && near(pts[1].y, 50), "symmetric midpoint");
    auto fine = FlowPinUI::connectionLine(Vec2(0, 0), Vec2(100, 100), 0.5f, 24);
    CHECK(fine[1].x > 5 * fine[1].y, "horizontal tangent at start");
    auto flat = FlowPinUI::connectionLine(Vec2(0, 0), Vec2(100, 100), 0.0f, 4);
    CHECK(near(flat[1].x, flat[1].y), "curvature 0 is straight");

    FlowGraph g;
    int gv = add<GetVec3Node>(g, Vec2(0, 0));
    int av = add<AddVectorNode>(g, Vec2(300, 200));
    g.addWire(gv, 0, av, 0);
    FlowPinUI ui(g);
    FlowWireView v = ui.wireView(0);
    CHECK(v.wire == 0 && !v.exec && !v.orphaned && v.color == flowPinColor(PinType::Vec3), "wire view");
    CHECK(near(v.points.front().x, ui.pinPosition(gv, 0, -1, false).x) && near(v.points.back().x, 300), "wire endpoints");
    Vec2 mid = v.points[v.points.size() / 2];
    CHECK(ui.wireAt(mid) == 0, "pick at curve");
    CHECK(ui.wireAt(Vec2(mid.x + 3, mid.y)) == 0, "pick within reach");
    CHECK(ui.wireAt(Vec2(mid.x, mid.y - 60)) == -1, "far point misses");
    CHECK(ui.wireAt(Vec2(-500, -500)) == -1, "AABB reject");
    CHECK(ui.wireView(7).wire == -1, "bad wire index");
}

static void testLinkFeedback() {
    FlowGraph g;
    int gv = add<GetVec3Node>(g, Vec2(0, 0));
    int av = add<AddVectorNode>(g, Vec2(300, 0));
    int ti = add<ToIntNode>(g, Vec2(0, 200));
    int ad = add<AddNode>(g, Vec2(300, 200));
    int dl = add<ExecDelayNode>(g, Vec2(0, 400));
    int p1 = add<ExecPrintNode>(g, Vec2(300, 400));
    int p2 = add<ExecPrintNode>(g, Vec2(300, 500));
    FlowPinUI ui(g);

    FlowLinkCheck c = ui.checkLink({av, 0, -1, true}, {av, 1, -1, true});
    CHECK(!c.ok && c.reason == "both pins are inputs", "input-input refused");
    c = ui.checkLink({av, 0, -1, true}, {gv, 0, -1, false});
    CHECK(c.ok && c.wire.sourceNode == gv && c.wire.targetNode == av, "drag from input normalises");
    CHECK(has(c.tooltip, "Connect Get Vec3 (GetVec3).value to Add Vector (AddVector).a"), "connect tooltip");
    CHECK(c.replacesWire == -1, "nothing replaced");
    g.addWire(gv, 0, av, 0);
    c = ui.checkLink({gv, 0, -1, false}, {av, 0, -1, true});
    CHECK(!c.ok && c.reason == "already connected", "duplicate refused");
    c = ui.checkLink({ti, 0, -1, false}, {ad, 0, -1, true});
    CHECK(c.ok && has(c.tooltip, "Converts Integer to Float"), "conversion note");
    c = ui.checkLink({gv, 0, -1, false}, {ad, 0, -1, true});
    CHECK(!c.ok && has(c.reason, "incompatible"), "type mismatch reason");

    int gv2 = add<GetVec3Node>(g, Vec2(0, 100));
    c = ui.checkLink({gv2, 0, -1, false}, {av, 0, -1, true});
    CHECK(c.ok && c.replacesWire == 0 && has(c.tooltip, "Replaces the existing connection"), "data input replacement");

    CHECK(g.splitPin(av, 1, true), "split b");
    c = ui.checkLink({gv2, 0, -1, false}, {av, 1, -1, true});
    CHECK(!c.ok && has(c.reason, "split"), "split parent refused");
    c = ui.checkLink({ad, 0, -1, false}, {av, 1, 1, true});
    CHECK(c.ok && c.wire.targetComp == 1, "float into component");

    g.addWire(dl, 0, p1, 0);
    c = ui.checkLink({dl, 0, -1, false}, {p2, 0, -1, true});
    CHECK(c.ok && c.replacesWire >= 0 && has(c.tooltip, "Replaces"), "exec output replacement");
    CHECK(!ui.checkLink({}, {p2, 0, -1, true}).ok, "invalid hit refused");
}

static void testContextMenuAndUndo() {
    FlowGraph g;
    int gv = add<GetVec3Node>(g, Vec2(0, 0));
    int av = add<AddVectorNode>(g, Vec2(300, 0));
    int ad = add<AddNode>(g, Vec2(0, 200));
    int ad2 = add<AddNode>(g, Vec2(0, 300));
    FlowGraphEditor ed(&g);
    FlowPinUI ui(g);

    // Unlinked composite input.
    auto acts = ui.pinActions({av, 0, -1, true});
    const FlowPinAction* split = findAction(acts, FlowPinActionKind::SplitStructPin);
    CHECK(split && split->enabled && split->section == "Pin Actions", "split offered");
    const FlowPinAction* brk = findAction(acts, FlowPinActionKind::BreakThisLink);
    CHECK(brk && !brk->enabled && brk->tooltip == "This pin has no links.", "break disabled with reason");
    const FlowPinAction* rst = findAction(acts, FlowPinActionKind::ResetToDefault);
    CHECK(rst && !rst->enabled && rst->tooltip == "Already at the default value.", "reset disabled at default");
    CHECK(!findAction(acts, FlowPinActionKind::RecombinePin), "no recombine on whole pin");

    // Linked: split disabled.
    g.addWire(gv, 0, av, 0);
    acts = ui.pinActions({av, 0, -1, true});
    split = findAction(acts, FlowPinActionKind::SplitStructPin);
    CHECK(split && !split->enabled && split->tooltip == "Break this pin's link before splitting it.", "split disabled when linked");
    brk = findAction(acts, FlowPinActionKind::BreakThisLink);
    CHECK(brk && brk->enabled && brk->wire.sourceNode == gv, "break this link");
    const FlowPinAction* jump = findAction(acts, FlowPinActionKind::JumpToNode);
    CHECK(jump && jump->node == gv && jump->label == "Jump to Get Vec3 (GetVec3)", "jump to source");
    rst = findAction(acts, FlowPinActionKind::ResetToDefault);
    CHECK(rst && !rst->enabled && has(rst->tooltip, "linked"), "reset disabled when linked");
    CHECK(!ui.apply(ed, {av, 0, -1, true}, *split), "disabled action not applied");
    CHECK(ui.apply(ed, {av, 0, -1, true}, *jump) && g.wireCount() == 1, "jump makes no edit");
    CHECK(!ed.canUndo(), "jump not on undo stack");

    // Break, then split, with undo/redo.
    CHECK(ui.apply(ed, {av, 0, -1, true}, *brk) && g.wireCount() == 0, "break applied");
    CHECK(ed.lastEditLabel() == "Break This Link", "undo label");
    CHECK(ui.applyKind(ed, {av, 0, -1, true}, FlowPinActionKind::SplitStructPin) && g.node(av)->inputs[0].split, "split applied");
    ed.undo();
    CHECK(!g.node(av)->inputs[0].split && g.wireCount() == 0, "undo split");
    ed.undo();
    CHECK(g.wireCount() == 1 && g.wires()[0].sourceNode == gv, "undo break restores wire");
    ed.redo();
    ed.redo();
    CHECK(g.wireCount() == 0 && g.node(av)->inputs[0].split, "redo both");

    // Components: wire b.y? Use split a's y.
    CHECK(g.addComponentWire(ad, 0, -1, av, 0, 1), "float into a.y");
    acts = ui.pinActions({av, 0, 1, true});
    const FlowPinAction* rec = findAction(acts, FlowPinActionKind::RecombinePin);
    CHECK(rec && rec->label == "Recombine A" && !rec->enabled &&
          rec->tooltip == "Break the links to every component before recombining.", "recombine disabled with reason");
    CHECK(!findAction(acts, FlowPinActionKind::SplitStructPin), "no split on a component");
    auto other = ui.pinActions({av, 0, 0, true});
    CHECK(!findAction(other, FlowPinActionKind::BreakThisLink)->enabled, "a.x has its own (no) links");
    CHECK(findAction(other, FlowPinActionKind::ResetToDefault) != nullptr, "component reset offered");
    CHECK(ui.applyKind(ed, {av, 0, 1, true}, FlowPinActionKind::BreakThisLink) && g.wireCount() == 0, "break component link");
    CHECK(ui.applyKind(ed, {av, 0, 1, true}, FlowPinActionKind::RecombinePin) && !g.node(av)->inputs[0].split, "recombine");
    CHECK(ed.lastEditLabel() == "Recombine Struct Pin", "recombine label");

    // Output with several links: Break All + Break Link To... entries.
    g.addWire(ad, 0, ad2, 0);
    g.addWire(ad, 0, ad2, 1);
    acts = ui.pinActions({ad, 0, -1, false});
    CHECK(findAction(acts, FlowPinActionKind::BreakAllLinks) != nullptr, "break all offered");
    CHECK(countAction(acts, FlowPinActionKind::BreakLink) == 2, "one Break Link To entry per wire");
    CHECK(!findAction(acts, FlowPinActionKind::BreakThisLink), "no single break when >1 links");
    CHECK(countAction(acts, FlowPinActionKind::JumpToNode) == 1, "jump entries deduplicated per node");
    CHECK(!findAction(acts, FlowPinActionKind::ResetToDefault), "outputs have no reset");
    const FlowPinAction* to = nullptr;
    for (const auto& a : acts) if (a.kind == FlowPinActionKind::BreakLink && a.wire.targetPin == 1) to = &a;
    CHECK(to && to->section == "Break Link To" && has(to->label, ".b"), "break link to label");
    CHECK(ui.apply(ed, {ad, 0, -1, false}, *to) && g.wireCount() == 1 && g.wires()[0].targetPin == 0, "break one link");
    g.addWire(ad, 0, ad2, 1);
    CHECK(ui.applyKind(ed, {ad, 0, -1, false}, FlowPinActionKind::BreakAllLinks) && g.wireCount() == 0, "break all");
    ed.undo();
    CHECK(g.wireCount() == 2, "undo break all");

    // Exec pins: no split, no reset.
    int dl = add<ExecDelayNode>(g, Vec2(0, 500));
    acts = ui.pinActions({dl, 0, -1, true});
    CHECK(!findAction(acts, FlowPinActionKind::SplitStructPin) && !findAction(acts, FlowPinActionKind::ResetToDefault),
          "exec pin: no split / reset");
    CHECK(ui.pinActions({dl, 9, -1, true}).empty() && ui.pinActions({dl, 0, 0, true}).empty(), "bad hit -> no actions");
}

static void testResetToDefault() {
    FlowGraph g;
    int dl = add<ExecDelayNode>(g, Vec2(0, 0));
    int av = add<AddVectorNode>(g, Vec2(300, 0));
    FlowGraphEditor ed(&g);
    FlowPinUI ui(g);
    FlowPin def;
    CHECK(ui.defaultPinValue(dl, 1, true, def) && near(def.floatValue, 1.0f), "fresh-node default (1.0)");
    FlowPin five; five.type = PinType::Float; five.floatValue = 5.0f;
    CHECK(g.setInputDefault(dl, 1, five) && near(g.node(dl)->inputs[1].floatValue, 5), "setInputDefault");
    CHECK(!g.setInputDefault(dl, 0, five), "exec input has no default");
    auto acts = ui.pinActions({dl, 1, -1, true});
    const FlowPinAction* r = findAction(acts, FlowPinActionKind::ResetToDefault);
    CHECK(r && r->enabled, "reset enabled when changed");
    CHECK(ui.apply(ed, {dl, 1, -1, true}, *r) && near(g.node(dl)->inputs[1].floatValue, 1.0f), "reset to 1.0");
    CHECK(!findAction(ui.pinActions({dl, 1, -1, true}), FlowPinActionKind::ResetToDefault)->enabled, "disabled after reset");
    ed.undo();
    CHECK(near(g.node(dl)->inputs[1].floatValue, 5.0f), "undo reset");

    FlowPin iv; iv.type = PinType::Int; iv.intValue = 3;
    CHECK(g.setInputDefault(dl, 1, iv) && near(g.node(dl)->inputs[1].floatValue, 3.0f), "int converts to float default");

    CHECK(g.splitPin(av, 1, true) && g.setComponentDefault(av, 1, 2, 7.0f), "component default");
    CHECK(ui.layout(av).inputs[3].valueText == "7", "component shows its value");
    CHECK(ui.applyKind(ed, {av, 1, 2, true}, FlowPinActionKind::ResetToDefault) && near(g.node(av)->inputs[1].vec3Value.z, 0),
          "component reset");
}

static void testOrphanedPins() {
    FlowGraph g;
    int lv = add<LengthVectorNode>(g, Vec2(0, 0));
    int ad = add<AddNode>(g, Vec2(300, 0));
    g.addWire(lv, 0, ad, 0);
    auto rep = g.setPinType(lv, 0, false, PinType::String);
    CHECK(rep.ok && rep.orphaned == 1, "orphan created");
    FlowGraphEditor ed(&g);
    FlowPinUI ui(g);

    auto ms = ui.markers();
    CHECK(ms.size() == 1 && ms[0].node == lv && ms[0].pin == 1 && !ms[0].input && ms[0].wires == 1 && ms[0].error,
          "orphan marker");
    CHECK(has(ms[0].message, "'result' (float)") && has(ms[0].message, "still has 1 wire"), "marker message");

    FlowNodeLayout L = ui.layout(lv);
    CHECK(L.outputs.size() == 2 && L.outputs[1].orphaned && L.outputs[1].color == kFlowOrphanColor, "orphan slot red");
    CHECK(has(L.outputs[1].tooltip, "Orphaned") && has(L.outputs[1].tooltip, "Reconnect"), "orphan tooltip");
    CHECK(ui.wireView(0).orphaned && ui.wireView(0).color == kFlowOrphanColor, "orphan wire red");
    CHECK(has(ui.formatNode(lv), "ORPHANED (1 wire)"), "text view marks orphan");

    FlowLinkCheck c = ui.checkLink({lv, 1, -1, false}, {ad, 1, -1, true});
    CHECK(!c.ok && has(c.reason, "orphaned"), "orphan takes no new wires");

    auto acts = ui.pinActions({lv, 1, -1, false});
    const FlowPinAction* rm = findAction(acts, FlowPinActionKind::RemoveOrphanedPin);
    CHECK(rm && rm->enabled && rm->tooltip == "Removes the pin and its 1 wire.", "remove orphan offered");
    CHECK(!findAction(acts, FlowPinActionKind::SplitStructPin), "no split on orphan");

    // Breaking the last link drops the orphan in the same undo step.
    CHECK(ui.applyKind(ed, {lv, 1, -1, false}, FlowPinActionKind::BreakThisLink), "break orphan link");
    CHECK(g.wireCount() == 0 && g.node(lv)->outputs.size() == 1 && ui.markers().empty(), "orphan pin dropped");
    ed.undo();
    CHECK(g.wireCount() == 1 && g.node(lv)->outputs.size() == 2 && g.node(lv)->outputs[1].orphaned, "undo restores orphan");

    CHECK(ui.apply(ed, {lv, 1, -1, false}, *findAction(ui.pinActions({lv, 1, -1, false}),
                                                        FlowPinActionKind::RemoveOrphanedPin)), "remove orphan");
    CHECK(g.wireCount() == 0 && g.orphanedPins().empty(), "orphan + wire removed");
    ed.undo();
    CHECK(g.orphanedPins().size() == 1 && g.wireCount() == 1, "undo remove");
    CHECK(ui.removeAllOrphanedPins(ed) == 1 && g.orphanedPins().empty(), "remove all orphans");
    ed.undo();

    // Unwired orphan = warning.
    CHECK(g.removeWire(lv, 1, ad, 0), "unwire orphan");
    ms = ui.markers();
    CHECK(ms.size() == 1 && !ms[0].error && ms[0].wires == 0 && has(ms[0].message, "remove the pin"), "unwired orphan warning");
    CHECK(ui.pinActions({lv, 1, -1, false})[0].tooltip == "Removes the pin.", "remove tooltip without wires");
}

static void testEditPinsAndSnapshots() {
    FlowGraph g;
    int av = add<AddVectorNode>(g, Vec2(0, 0));
    int gv = add<GetVec3Node>(g, Vec2(0, 0));
    FlowGraphEditor ed(&g);
    CHECK(!ed.editPins(av, "noop", [](FlowGraph&) { return true; }) && !ed.canUndo(), "no change -> no command");
    CHECK(!ed.editPins(av, "fail", [&](FlowGraph& gr) { gr.splitPin(av, 0, true); return false; }), "failed edit");
    CHECK(!g.node(av)->inputs[0].split, "failed edit rolled back");
    CHECK(!ed.editPins(99, "bad", [](FlowGraph&) { return true; }), "bad node");

    auto snap = g.captureNodeEdit(av);
    CHECK(snap.index == av && snap.inputs.size() == 2, "capture");
    g.addWire(gv, 0, av, 0);
    CHECK(g.restoreNodeEdit(snap) && g.wireCount() == 0, "restore wires");
    auto bad = snap; bad.id += 1000;
    CHECK(!g.restoreNodeEdit(bad), "id mismatch refused");
    bad = snap; bad.wires.push_back(FlowWire{5, 0, av, 0, -1, -1});
    CHECK(!g.restoreNodeEdit(bad), "dangling wire refused");

    // Text view of a split pin with a component link.
    int ad = add<AddNode>(g, Vec2(0, 0));
    CHECK(g.splitPin(av, 1, true) && g.addComponentWire(ad, 0, -1, av, 1, 1), "setup split link");
    const std::string txt = FlowPinUI(g).formatNode(av);
    CHECK(has(txt, "[split]") && has(txt, ".y") && has(txt, "<- Add.result"), "text view: split + link");
    CHECK(has(txt, "> a") && has(txt, "< result"), "text view: sides");
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testCapitalizeAndTypes();
    testLayoutAndSplitRows();
    testPositionsAndHotzones();
    testBezierAndWirePicking();
    testLinkFeedback();
    testContextMenuAndUndo();
    testResetToDefault();
    testOrphanedPins();
    testEditPinsAndSnapshots();
    std::printf("flow_pin_ui_test: %d passed, %d failed\n", gPass, gFail);
    return gFail ? 1 : 0;
}
