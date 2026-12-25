#pragma once
// ============================================================================
// FlowPinUI — pin-level editor model for FM Flow graphs.
//
// What the canvas needs to show and edit split struct pins and orphaned pins,
// independent of the widget toolkit (Studio's ImGui panel, a web canvas, or
// tests drive the same model):
//
//   * layout()       per-node slot rows. A split pin expands into one row per
//                    component, flowing down from its anchor row; the other
//                    side is not pushed (Orchestrator graph_node.cpp
//                    _update_pins / get_slot_pins).
//   * pinPosition()  port centres in canvas space.
//   * pinAt()        port hot zones (Godot GraphEdit::is_in_port_hotzone:
//                    outer + inner extents, row-high, ignored when the port is
//                    covered by a node drawn above it).
//   * connectionLine / wireAt()   cubic bezier wires with horizontal
//                    tangents, curvature 0.5 (GraphEdit::get_connection_line)
//                    and closest-wire picking with an AABB pre-check
//                    (get_closest_connection_at_point).
//   * checkLink()    drag feedback: why a wire is refused (FlowGraph::canLink)
//                    or what it will do ("replaces the existing connection",
//                    "converts int to float").
//   * pinActions()   the pin context menu (Orchestrator graph_panel.cpp
//                    _show_pin_context_menu): Split Struct Pin / Recombine,
//                    Break This Link / Break All Pin Links / Break Link To...,
//                    Jump to connected node, Reset to Default Value, plus
//                    Remove Orphaned Pin. Unavailable actions stay in the menu
//                    disabled, with the reason as tooltip.
//   * apply()        performs an action as ONE undoable FlowGraphEditor
//                    command.
//   * markers()      orphaned-pin diagnostics for the canvas and the error
//                    list (Unreal shows these as compile errors).
//   * formatNode()   a plain-text view of a node's pins for the inspector
//                    panel and logs.
//
// Improvement over the references: breaking the last link of an orphaned pin
// removes the pin in the same undo step (Unreal removes link-less orphans on
// the next reconstruction; Orchestrator leaves them until refresh).
// ============================================================================
#include "FlowInspector.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace fm {

// ---- Type presentation -----------------------------------------------------
// Friendly type name for tooltips (Orchestrator get_friendly_type_name).
inline const char* flowPinFriendlyType(PinType t) {
    switch (t) {
    case PinType::Float:  return "Float";
    case PinType::Int:    return "Integer";
    case PinType::Vec2:   return "Vector2";
    case PinType::Vec3:   return "Vector3";
    case PinType::Vec4:   return "Vector4";
    case PinType::Bool:   return "Boolean";
    case PinType::String: return "String";
    case PinType::Exec:   return "Execution";
    case PinType::Any:    return "Wildcard";
    case PinType::None:   return "None";
    }
    return "None";
}

// Port / wire colour by type, 0xRRGGBBAA (Unreal schema colours, which
// Orchestrator also follows: bool maroon, int sea green, float lime,
// string magenta, vectors gold, exec white, wildcard grey).
inline std::uint32_t flowPinColor(PinType t) {
    switch (t) {
    case PinType::Float:  return 0xA0F43CFFu;
    case PinType::Int:    return 0x1FE3AFFFu;
    case PinType::Vec2:   return 0xF2C94CFFu;
    case PinType::Vec3:   return 0xFFC72CFFu;
    case PinType::Vec4:   return 0xE8A33CFFu;
    case PinType::Bool:   return 0x940000FFu;
    case PinType::String: return 0xFB00D1FFu;
    case PinType::Exec:   return 0xFFFFFFFFu;
    case PinType::Any:    return 0x9A9A9AFFu;
    case PinType::None:   return 0x5A5A5AFFu;
    }
    return 0x5A5A5AFFu;
}
constexpr std::uint32_t kFlowOrphanColor = 0xFF3B30FFu;

// "move_speed" / "moveSpeed" / "position.x" -> "Move Speed" / "Position X"
// (Godot String::capitalize, used for pin captions).
inline std::string flowCapitalize(const std::string& s) {
    std::string out;
    bool newWord = true;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == '_' || c == '.' || c == ' ' || c == '-') {
            if (!out.empty() && out.back() != ' ') out += ' ';
            newWord = true;
            continue;
        }
        const bool lowerBefore = i > 0 && std::islower(static_cast<unsigned char>(s[i - 1]));
        if (std::isupper(c) && lowerBefore && !out.empty() && out.back() != ' ') { out += ' '; newWord = true; }
        out += newWord ? static_cast<char>(std::toupper(c)) : static_cast<char>(c);
        newWord = false;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// ---- Canvas metrics ----------------------------------------------------------
struct FlowCanvasStyle {
    float headerHeight = 24.0f;   // title bar
    float rowHeight = 22.0f;      // one slot row (GraphNode separation + font)
    float charWidth = 7.0f;       // average glyph width of the pin font
    float minWidth = 120.0f;
    float columnGap = 24.0f;      // space between input and output captions
    float padding = 8.0f;
    float portIcon = 12.0f;       // port icon height
    float hotzoneInner = 8.0f;    // GraphEdit port_hotzone_inner_extent
    float hotzoneOuter = 12.0f;   // GraphEdit port_hotzone_outer_extent
    float curvature = 0.5f;       // GraphEdit lines_curvature
    float lineThickness = 4.0f;   // GraphEdit lines_thickness
    int curveSegments = 24;       // tessellation of one wire
};

struct FlowRect {
    Vec2 position{0, 0};
    Vec2 size{0, 0};
    bool contains(Vec2 p) const {
        return p.x >= position.x && p.y >= position.y && p.x < position.x + size.x && p.y < position.y + size.y;
    }
};

// Port drawing style (Orchestrator slot type: 0 exec, 1 data, 2 any).
enum class FlowPortShape { Exec, Data, Any };

// One visible port row.
struct FlowSlotView {
    int pin = -1;
    int comp = -1;              // component of a split pin, -1 = whole pin
    bool input = true;
    int row = -1;
    PinType type = PinType::None;   // Float for a component
    std::string name;           // "position.x" for components
    std::string caption;        // "Position X"
    std::string typeName;       // friendly
    FlowPortShape shape = FlowPortShape::Data;
    bool component = false;     // a sub-pin of a split pin
    bool orphaned = false;
    bool connected = false;
    int linkCount = 0;
    bool showsDefault = false;  // unwired data input: inline value editor
    std::string valueText;
    std::uint32_t color = 0;
    std::string tooltip;
};

struct FlowNodeLayout {
    int node = -1;
    std::vector<FlowSlotView> inputs, outputs;
    int rows = 0;
    FlowRect rect;
    // rowSlots[r] = {input slot index, output slot index}; -1 = empty side.
    std::vector<std::pair<int, int>> rowSlots;
};

// A port under the cursor / a pin the user right-clicked.
struct FlowPinHit {
    int node = -1;
    int pin = -1;
    int comp = -1;
    bool input = true;
    bool valid() const { return node >= 0 && pin >= 0; }
};

enum class FlowPinActionKind {
    SplitStructPin,
    RecombinePin,
    BreakThisLink,
    BreakAllLinks,
    BreakLink,           // one entry of the "Break Link To..." submenu
    JumpToNode,          // canvas centres on `node`; no graph edit
    ResetToDefault,
    RemoveOrphanedPin,
};

struct FlowPinAction {
    FlowPinActionKind kind = FlowPinActionKind::BreakThisLink;
    std::string label;
    std::string section;     // "Pin Actions", "Break Link To", "Jump to connected node"
    bool enabled = true;
    std::string tooltip;     // the reason when disabled
    FlowWire wire;           // BreakLink / BreakThisLink
    int node = -1;           // JumpToNode target
};

struct FlowLinkCheck {
    bool ok = false;
    std::string reason;      // why refused ("" when ok)
    std::string tooltip;     // drag tooltip either way
    FlowWire wire;           // normalised output -> input wire
    int replacesWire = -1;   // index of the wire this link would replace
};

enum class FlowPinMarkerKind { OrphanedPin };

struct FlowPinMarker {
    FlowPinMarkerKind kind = FlowPinMarkerKind::OrphanedPin;
    int node = -1;
    int pin = -1;
    bool input = true;
    int wires = 0;
    bool error = true;       // wired orphan = compile error; unwired = warning
    std::string message;
};

struct FlowWireView {
    int wire = -1;
    std::vector<Vec2> points;
    std::uint32_t color = 0;
    bool exec = false;
    bool orphaned = false;
};

// ============================================================================
class FlowPinUI {
public:
    explicit FlowPinUI(const FlowGraph& graph, FlowCanvasStyle style = FlowCanvasStyle{})
        : graph_(&graph), style_(style) {}

    const FlowCanvasStyle& style() const { return style_; }
    void setStyle(const FlowCanvasStyle& s) { style_ = s; }

    // ---- Layout --------------------------------------------------------------
    FlowNodeLayout layout(int index) const {
        FlowNodeLayout L;
        const FlowNode* n = graph_->node(index);
        if (!n) return L;
        L.node = index;
        L.inputs = sideSlots(index, true);
        L.outputs = sideSlots(index, false);
        const int rows = std::max(placeRows(L.inputs), placeRows(L.outputs));
        L.rows = rows;
        L.rowSlots.assign(static_cast<std::size_t>(rows), {-1, -1});
        for (int i = 0; i < static_cast<int>(L.inputs.size()); ++i) L.rowSlots[L.inputs[i].row].first = i;
        for (int i = 0; i < static_cast<int>(L.outputs.size()); ++i) L.rowSlots[L.outputs[i].row].second = i;

        // Width: the title, or the widest input caption (+ inline value)
        // beside the widest output caption on the same row.
        float width = std::max(style_.minWidth, textWidth(n->label.empty() ? n->type : n->label) + 2 * style_.padding);
        for (const auto& rs : L.rowSlots) {
            float w = 2 * style_.padding + style_.columnGap;
            if (rs.first >= 0) {
                const FlowSlotView& s = L.inputs[rs.first];
                w += textWidth(s.caption) + style_.portIcon;
                if (s.showsDefault) w += textWidth(s.valueText) + style_.padding;
            }
            if (rs.second >= 0) w += textWidth(L.outputs[rs.second].caption) + style_.portIcon;
            width = std::max(width, w);
        }
        L.rect.position = n->position;
        L.rect.size = Vec2(width, style_.headerHeight + rows * style_.rowHeight + style_.padding);
        return L;
    }

    FlowRect nodeRect(int index) const { return layout(index).rect; }

    // Port centre of a pin (comp -1) or a split pin's component, canvas
    // space. A split pin's parent has no port; asking for it returns the
    // first component's position. {NaN, NaN} if the pin does not exist.
    Vec2 pinPosition(int index, int pin, int comp, bool input) const {
        const FlowNodeLayout L = layout(index);
        return portOf(L, pin, comp, input);
    }

    // ---- Hit testing -----------------------------------------------------------
    // The port whose hot zone contains `p`. Nodes later in the graph are
    // drawn above earlier ones; a port covered by such a node is ignored.
    // When hot zones overlap, the nearest port centre wins.
    FlowPinHit pinAt(Vec2 p) const {
        std::vector<FlowNodeLayout> all = layouts();
        FlowPinHit best;
        float bestD = std::numeric_limits<float>::max();
        for (int i = static_cast<int>(all.size()) - 1; i >= 0; --i) {
            const FlowNodeLayout& L = all[static_cast<std::size_t>(i)];
            for (int side = 0; side < 2; ++side) {
                const bool input = side == 0;
                for (const FlowSlotView& s : input ? L.inputs : L.outputs) {
                    const Vec2 c = slotPosition(L, s);
                    if (!inHotzone(c, input, p)) continue;
                    if (coveredAbove(all, i, p)) continue;
                    const float d = (p - c).length();
                    if (d < bestD) { bestD = d; best = {i, s.pin, s.comp, input}; }
                }
            }
        }
        return best;
    }

    // Godot is_in_port_hotzone: an input (left) port's zone reaches
    // `hotzoneOuter` to the left and `hotzoneInner` into the node; outputs
    // mirror it. Height = max(port icon, row height).
    bool inHotzone(Vec2 port, bool input, Vec2 p) const {
        const float h = std::max(style_.portIcon, style_.rowHeight);
        FlowRect r;
        r.position = Vec2(port.x - (input ? style_.hotzoneOuter : style_.hotzoneInner), port.y - h / 2);
        r.size = Vec2(style_.hotzoneInner + style_.hotzoneOuter, h);
        return r.contains(p);
    }

    // ---- Wires -------------------------------------------------------------------
    // Cubic bezier with horizontal tangents; control offset =
    // |to.x - from.x| * curvature (GraphEdit::get_connection_line). Returns
    // segments + 1 points; curvature 0 gives a straight line.
    static std::vector<Vec2> connectionLine(Vec2 from, Vec2 to, float curvature, int segments = 24) {
        std::vector<Vec2> pts;
        if (segments < 1) segments = 1;
        const float off = std::fabs(to.x - from.x) * curvature;
        const Vec2 c1(from.x + off, from.y), c2(to.x - off, to.y);
        pts.reserve(static_cast<std::size_t>(segments) + 1);
        for (int i = 0; i <= segments; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(segments), u = 1 - t;
            pts.push_back(from * (u * u * u) + c1 * (3 * u * u * t) + c2 * (3 * u * t * t) + to * (t * t * t));
        }
        return pts;
    }

    FlowWireView wireView(int wireIndex) const {
        FlowWireView v;
        const auto& wires = graph_->wires();
        if (wireIndex < 0 || wireIndex >= static_cast<int>(wires.size())) return v;
        const FlowWire& w = wires[static_cast<std::size_t>(wireIndex)];
        const FlowNode* s = graph_->node(w.sourceNode);
        const FlowNode* t = graph_->node(w.targetNode);
        if (!s || !t || w.sourcePin >= static_cast<int>(s->outputs.size()) ||
            w.targetPin >= static_cast<int>(t->inputs.size()))
            return v;
        const FlowPin& so = s->outputs[w.sourcePin];
        const FlowPin& ti = t->inputs[w.targetPin];
        v.wire = wireIndex;
        v.exec = so.type == PinType::Exec;
        v.orphaned = so.orphaned || ti.orphaned;
        v.color = v.orphaned ? kFlowOrphanColor : flowPinColor(w.sourceComp >= 0 ? PinType::Float : so.type);
        const Vec2 a = pinPosition(w.sourceNode, w.sourcePin, w.sourceComp, false);
        const Vec2 b = pinPosition(w.targetNode, w.targetPin, w.targetComp, true);
        v.points = connectionLine(a, b, style_.curvature, style_.curveSegments);
        return v;
    }

    // Closest wire within lineThickness / 2 + maxDistance of `p`, or -1
    // (GraphEdit::get_closest_connection_at_point).
    int wireAt(Vec2 p, float maxDistance = 4.0f) const {
        const float reach = style_.lineThickness / 2 + maxDistance;
        int best = -1;
        float bestD = std::numeric_limits<float>::max();
        for (int i = 0; i < graph_->wireCount(); ++i) {
            const FlowWireView v = wireView(i);
            if (v.points.size() < 2) continue;
            Vec2 lo = v.points[0], hi = v.points[0];
            for (const Vec2& q : v.points) {
                lo = Vec2(std::min(lo.x, q.x), std::min(lo.y, q.y));
                hi = Vec2(std::max(hi.x, q.x), std::max(hi.y, q.y));
            }
            if (p.x < lo.x - reach || p.y < lo.y - reach || p.x > hi.x + reach || p.y > hi.y + reach) continue;
            for (std::size_t k = 1; k < v.points.size(); ++k) {
                const float d = segmentDistance(p, v.points[k - 1], v.points[k]);
                if (d <= reach && d < bestD) { bestD = d; best = i; }
            }
        }
        return best;
    }

    // ---- Link drag feedback ------------------------------------------------------
    // `from` is where the drag started, `to` the port under the cursor; either
    // may be the output end.
    FlowLinkCheck checkLink(const FlowPinHit& from, const FlowPinHit& to) const {
        FlowLinkCheck r;
        if (!from.valid() || !to.valid()) { r.reason = "no pin under the cursor"; r.tooltip = r.reason; return r; }
        if (from.input == to.input) {
            r.reason = from.input ? "both pins are inputs" : "both pins are outputs";
            r.tooltip = r.reason;
            return r;
        }
        const FlowPinHit& out = from.input ? to : from;
        const FlowPinHit& in = from.input ? from : to;
        r.wire = FlowWire{out.node, out.pin, in.node, in.pin, out.comp, in.comp};
        const auto& wires = graph_->wires();
        for (const FlowWire& w : wires) {
            if (sameWire(w, r.wire)) { r.reason = "already connected"; r.tooltip = r.reason; return r; }
        }
        r.reason = graph_->canLink(out.node, out.pin, out.comp, in.node, in.pin, in.comp);
        if (!r.reason.empty()) { r.tooltip = r.reason; return r; }
        r.ok = true;
        const FlowPin& so = graph_->node(out.node)->outputs[out.pin];
        const FlowPin& ti = graph_->node(in.node)->inputs[in.pin];
        // Mirrors FlowGraph::link(): an exec output drives one node; a data
        // input (or input component) has one source.
        for (int i = 0; i < static_cast<int>(wires.size()); ++i) {
            const FlowWire& w = wires[static_cast<std::size_t>(i)];
            const bool replaced = so.type == PinType::Exec
                ? (w.sourceNode == out.node && w.sourcePin == out.pin)
                : (w.targetNode == in.node && w.targetPin == in.pin && w.targetComp == in.comp);
            if (replaced) { r.replacesWire = i; break; }
        }
        std::string t = "Connect " + slotCaption(out.node, out.pin, out.comp, false) + " to " +
                        slotCaption(in.node, in.pin, in.comp, true);
        const PinType st = out.comp >= 0 ? PinType::Float : so.type;
        const PinType tt = in.comp >= 0 ? PinType::Float : ti.type;
        if (st != tt && st != PinType::Any && tt != PinType::Any)
            t += std::string("\nConverts ") + flowPinFriendlyType(st) + " to " + flowPinFriendlyType(tt);
        if (r.replacesWire >= 0) t += "\nReplaces the existing connection";
        r.tooltip = t;
        return r;
    }

    // ---- Context menu ----------------------------------------------------------
    std::vector<FlowPinAction> pinActions(const FlowPinHit& h) const {
        std::vector<FlowPinAction> acts;
        const FlowPin* p = pinOf(h);
        if (!p) return acts;
        const std::string kPin = "Pin Actions";
        const bool exec = p->type == PinType::Exec;

        // Split / Recombine (never for exec or orphaned pins).
        if (h.comp >= 0) {
            FlowPinAction a = makeAction(FlowPinActionKind::RecombinePin, "Recombine " + flowCapitalize(p->name), kPin);
            a.enabled = graph_->canRecombinePin(h.node, h.pin, h.input);
            if (!a.enabled) a.tooltip = "Break the links to every component before recombining.";
            acts.push_back(a);
        } else if (!exec && !p->orphaned && pinTypeIsComposite(p->type)) {
            FlowPinAction a = makeAction(FlowPinActionKind::SplitStructPin, "Split Struct Pin", kPin);
            a.enabled = graph_->canSplitPin(h.node, h.pin, h.input);
            if (!a.enabled) a.tooltip = "Break this pin's link before splitting it.";
            acts.push_back(a);
        }

        if (p->orphaned) {
            const int n = static_cast<int>(slotWires(h).size());
            FlowPinAction a = makeAction(FlowPinActionKind::RemoveOrphanedPin, "Remove Orphaned Pin", kPin);
            a.tooltip = n ? "Removes the pin and its " + std::to_string(n) + (n == 1 ? " wire." : " wires.")
                          : "Removes the pin.";
            acts.push_back(a);
        }

        // Links.
        const std::vector<FlowWire> links = slotWires(h);
        if (links.size() > 1) {
            acts.push_back(makeAction(FlowPinActionKind::BreakAllLinks, "Break All Pin Links", kPin));
            for (const FlowWire& w : links) {
                FlowPinAction a = makeAction(FlowPinActionKind::BreakLink, "Break Link To " + otherEndCaption(w, h.input), "Break Link To");
                a.wire = w;
                acts.push_back(a);
            }
        } else {
            FlowPinAction a = makeAction(FlowPinActionKind::BreakThisLink, "Break This Link", kPin);
            a.enabled = !links.empty();
            if (a.enabled) a.wire = links[0]; else a.tooltip = "This pin has no links.";
            acts.push_back(a);
        }
        std::vector<int> seen;
        for (const FlowWire& w : links) {
            const int other = h.input ? w.sourceNode : w.targetNode;
            if (std::find(seen.begin(), seen.end(), other) != seen.end()) continue;
            seen.push_back(other);
            FlowPinAction a = makeAction(FlowPinActionKind::JumpToNode, "Jump to " + nodeCaption(other), "Jump to connected node");
            a.node = other;
            acts.push_back(a);
        }

        // Reset to default (data inputs only; Orchestrator shows it for
        // unlinked inputs — here it stays visible, disabled with a reason).
        if (h.input && !exec && !p->orphaned && p->type != PinType::None) {
            FlowPinAction a = makeAction(FlowPinActionKind::ResetToDefault, "Reset to Default Value", kPin);
            FlowPin def;
            if (!links.empty()) { a.enabled = false; a.tooltip = "The pin is linked; its value comes from the wire."; }
            else if (!defaultPinValue(h.node, h.pin, true, def)) { a.enabled = false; a.tooltip = "No default value is known for this pin."; }
            else if (h.comp >= 0 ? getPinComponent(*p, h.comp) == getPinComponent(def, h.comp) : sameValue(*p, def)) {
                a.enabled = false; a.tooltip = "Already at the default value.";
            }
            acts.push_back(a);
        }
        return acts;
    }

    // Performs `a` on the pin `h` as one undoable command. JumpToNode makes
    // no edit and returns true (the canvas centres on a.node). Returns false
    // for a disabled action or when nothing changed.
    bool apply(FlowGraphEditor& ed, const FlowPinHit& h, const FlowPinAction& a) const {
        if (!a.enabled || ed.graph() != graph_) return false;
        switch (a.kind) {
        case FlowPinActionKind::JumpToNode:
            return graph_->node(a.node) != nullptr;
        case FlowPinActionKind::SplitStructPin:
            return ed.editPins(h.node, "Split Struct Pin",
                               [&](FlowGraph& g) { return g.splitPin(h.node, h.pin, h.input); });
        case FlowPinActionKind::RecombinePin:
            return ed.editPins(h.node, "Recombine Struct Pin",
                               [&](FlowGraph& g) { return g.recombinePin(h.node, h.pin, h.input); });
        case FlowPinActionKind::BreakThisLink:
        case FlowPinActionKind::BreakLink:
            return ed.editPins(h.node, a.kind == FlowPinActionKind::BreakLink ? "Break Link" : "Break This Link",
                               [&](FlowGraph& g) {
                                   if (!removeWire(g, a.wire)) return false;
                                   dropBareOrphan(g, h);
                                   return true;
                               });
        case FlowPinActionKind::BreakAllLinks:
            return ed.editPins(h.node, "Break All Pin Links", [&](FlowGraph& g) {
                bool any = false;
                for (const FlowWire& w : slotWires(h)) any = removeWire(g, w) || any;
                if (any) dropBareOrphan(g, h);
                return any;
            });
        case FlowPinActionKind::RemoveOrphanedPin:
            return ed.editPins(h.node, "Remove Orphaned Pin", [&](FlowGraph& g) {
                const FlowPin* p = pinOf(h);
                if (!p || !p->orphaned) return false;
                return h.input ? g.removeInputPin(h.node, h.pin) : g.removeOutputPin(h.node, h.pin);
            });
        case FlowPinActionKind::ResetToDefault:
            return ed.editPins(h.node, "Reset to Default Value", [&](FlowGraph& g) {
                FlowPin def;
                if (!defaultPinValue(h.node, h.pin, true, def)) return false;
                if (h.comp >= 0) return g.setComponentDefault(h.node, h.pin, h.comp, getPinComponent(def, h.comp));
                return g.setInputDefault(h.node, h.pin, def);
            });
        }
        return false;
    }

    // Convenience: find the action of `kind` for `h` and apply it.
    bool applyKind(FlowGraphEditor& ed, const FlowPinHit& h, FlowPinActionKind kind) const {
        for (const FlowPinAction& a : pinActions(h))
            if (a.kind == kind) return apply(ed, h, a);
        return false;
    }

    // Removes every orphaned pin of every node (one undo step per node).
    int removeAllOrphanedPins(FlowGraphEditor& ed) const {
        int removed = 0;
        for (int n = 0; n < graph_->nodeCount(); ++n) {
            int count = 0;
            ed.editPins(n, "Remove Orphaned Pins", [&](FlowGraph& g) {
                FlowNode* node = g.node(n);
                for (int input = 1; input >= 0; --input) {
                    auto& pins = input ? node->inputs : node->outputs;
                    for (int p = static_cast<int>(pins.size()) - 1; p >= 0; --p)
                        if (pins[p].orphaned && (input ? g.removeInputPin(n, p) : g.removeOutputPin(n, p))) ++count;
                }
                return count > 0;
            });
            removed += count;
        }
        return removed;
    }

    // ---- Diagnostics -----------------------------------------------------------
    std::vector<FlowPinMarker> markers() const {
        std::vector<FlowPinMarker> out;
        for (const auto& ref : graph_->orphanedPins()) {
            const FlowPin* p = pinOf({ref.node, ref.pin, -1, ref.input});
            if (!p) continue;
            FlowPinMarker m;
            m.node = ref.node; m.pin = ref.pin; m.input = ref.input;
            m.wires = 0;
            for (const FlowWire& w : graph_->wires())
                if (ref.input ? (w.targetNode == ref.node && w.targetPin == ref.pin)
                              : (w.sourceNode == ref.node && w.sourcePin == ref.pin))
                    ++m.wires;
            m.error = m.wires > 0;
            std::ostringstream os;
            os << nodeCaption(ref.node) << ": " << (ref.input ? "input" : "output") << " '" << p->name << "' ("
               << pinTypeName(p->type) << ") no longer exists on the node";
            if (m.wires) os << " but still has " << m.wires << (m.wires == 1 ? " wire" : " wires")
                            << "; reconnect it or remove the pin";
            else os << "; remove the pin";
            m.message = os.str();
            out.push_back(m);
        }
        return out;
    }

    // ---- Text view -------------------------------------------------------------
    //   [2] Make Vector (MakeVec3)
    //     > a           float = 1
    //     > position    vec3 [split]
    //       > .x        float = 0      <- [0] Constant.value
    //     < result      float          -> 2 links
    //     ! value       int ORPHANED (1 wire)
    std::string formatNode(int index) const {
        const FlowNode* n = graph_->node(index);
        if (!n) return "";
        std::ostringstream os;
        os << "[" << index << "] " << nodeCaption(index) << "\n";
        for (int side = 0; side < 2; ++side) {
            const bool input = side == 0;
            const auto& pins = input ? n->inputs : n->outputs;
            for (int i = 0; i < static_cast<int>(pins.size()); ++i) {
                const FlowPin& p = pins[i];
                os << "  " << (p.orphaned ? '!' : (input ? '>' : '<')) << ' ' << pad(p.name, 14) << pinTypeName(p.type);
                if (p.orphaned) {
                    const int w = static_cast<int>(slotWires({index, i, -1, input}).size());
                    os << " ORPHANED (" << w << (w == 1 ? " wire)" : " wires)") << "\n";
                    continue;
                }
                if (p.split) {
                    os << " [split]\n";
                    for (int c = 0; c < pinComponentCount(p.type); ++c) {
                        os << "    " << (input ? '>' : '<') << ' ' << pad(std::string(".") + pinComponentName(p.type, c), 12)
                           << "float";
                        describeLinks(os, {index, i, c, input}, input ? std::to_string(getPinComponent(p, c)) : "");
                        os << "\n";
                    }
                    continue;
                }
                describeLinks(os, {index, i, -1, input},
                              input && p.type != PinType::Exec ? flowPinToString(p) : "");
                os << "\n";
            }
        }
        return os.str();
    }

    // ---- Defaults --------------------------------------------------------------
    // The value a pin had when its node was created: the node's computed
    // layout (allocatePins), else a fresh node of the same type, else the
    // zero value of the pin type.
    bool defaultPinValue(int index, int pin, bool input, FlowPin& out) const {
        const FlowNode* n = graph_->node(index);
        if (!n) return false;
        const auto& pins = input ? n->inputs : n->outputs;
        if (pin < 0 || pin >= static_cast<int>(pins.size())) return false;
        const FlowPin& cur = pins[pin];
        auto pick = [&](const std::vector<FlowPin>& from) {
            for (const FlowPin& f : from)
                if (f.name == cur.name && f.type == cur.type) { out = f; return true; }
            return false;
        };
        std::vector<FlowPin> ins, outs;
        if (n->allocatePins(*graph_, ins, outs) && pick(input ? ins : outs)) return true;
        if (auto fresh = createFlowNode(n->type)) {
            if (pick(input ? fresh->inputs : fresh->outputs)) return true;
        }
        out = FlowPin{};
        out.name = cur.name;
        out.type = cur.type;
        return cur.type != PinType::None && cur.type != PinType::Exec;
    }

private:
    static FlowPinAction makeAction(FlowPinActionKind kind, std::string label, std::string section) {
        FlowPinAction a;
        a.kind = kind; a.label = std::move(label); a.section = std::move(section);
        return a;
    }

    std::vector<FlowNodeLayout> layouts() const {
        std::vector<FlowNodeLayout> all;
        all.reserve(static_cast<std::size_t>(graph_->nodeCount()));
        for (int i = 0; i < graph_->nodeCount(); ++i) all.push_back(layout(i));
        return all;
    }

    // Godot: a port is ignored when a node drawn later covers the point.
    static bool coveredAbove(const std::vector<FlowNodeLayout>& all, int owner, Vec2 p) {
        for (std::size_t j = static_cast<std::size_t>(owner) + 1; j < all.size(); ++j)
            if (all[j].rect.contains(p)) return true;
        return false;
    }

    std::vector<FlowSlotView> sideSlots(int index, bool input) const {
        std::vector<FlowSlotView> out;
        const FlowNode* n = graph_->node(index);
        const auto& pins = input ? n->inputs : n->outputs;
        for (const auto& ps : graph_->pinSlots(index, input)) {
            const FlowPin& p = pins[ps.pin];
            FlowSlotView s;
            s.pin = ps.pin; s.comp = ps.comp; s.input = input;
            s.type = ps.type; s.name = ps.name;
            s.component = ps.comp >= 0;
            s.orphaned = p.orphaned;
            s.caption = flowCapitalize(ps.name);
            s.typeName = flowPinFriendlyType(s.type);
            s.shape = s.type == PinType::Exec ? FlowPortShape::Exec
                    : s.type == PinType::Any ? FlowPortShape::Any : FlowPortShape::Data;
            s.linkCount = static_cast<int>(slotWires({index, ps.pin, ps.comp, input}).size());
            s.connected = s.linkCount > 0;
            s.showsDefault = input && !s.connected && !s.orphaned && s.type != PinType::Exec && s.type != PinType::None;
            if (s.showsDefault)
                s.valueText = s.component ? trimFloat(getPinComponent(p, ps.comp)) : flowPinToString(p);
            s.color = s.orphaned ? kFlowOrphanColor : flowPinColor(s.type);
            s.tooltip = s.caption + "\n" + s.typeName;
            if (s.component) s.tooltip += std::string(" (component of ") + flowPinFriendlyType(p.type) + ")";
            if (s.showsDefault) s.tooltip += "\nValue: " + s.valueText;
            if (s.orphaned) {
                s.tooltip += "\nOrphaned: this pin no longer exists on the node. ";
                s.tooltip += s.connected ? "Reconnect its wires or remove it." : "Remove it.";
            } else if (!s.component && pinTypeIsComposite(p.type) && s.type != PinType::Exec) {
                s.tooltip += "\nRight click this pin to split it into components.";
            }
            out.push_back(std::move(s));
        }
        return out;
    }

    // Orchestrator row flow: pin i anchors at row i; a split pin's
    // components continue downward and push later pins on the SAME side.
    static int placeRows(std::vector<FlowSlotView>& slots) {
        int cursor = 0, lastPin = -1, rowOfPin = 0;
        for (FlowSlotView& s : slots) {
            if (s.pin != lastPin) { rowOfPin = std::max(cursor, s.pin); lastPin = s.pin; s.row = rowOfPin; }
            else s.row = cursor;
            cursor = s.row + 1;
        }
        return cursor;
    }

    Vec2 slotPosition(const FlowNodeLayout& L, const FlowSlotView& s) const {
        const float y = L.rect.position.y + style_.headerHeight + (static_cast<float>(s.row) + 0.5f) * style_.rowHeight;
        return Vec2(s.input ? L.rect.position.x : L.rect.position.x + L.rect.size.x, y);
    }

    Vec2 portOf(const FlowNodeLayout& L, int pin, int comp, bool input) const {
        const auto& slots = input ? L.inputs : L.outputs;
        for (const FlowSlotView& s : slots)
            if (s.pin == pin && (s.comp == comp || (comp < 0 && s.comp == 0))) return slotPosition(L, s);
        const float nan = std::numeric_limits<float>::quiet_NaN();
        return Vec2(nan, nan);
    }

    const FlowPin* pinOf(const FlowPinHit& h) const {
        const FlowNode* n = graph_->node(h.node);
        if (!n) return nullptr;
        const auto& pins = h.input ? n->inputs : n->outputs;
        if (h.pin < 0 || h.pin >= static_cast<int>(pins.size())) return nullptr;
        const FlowPin& p = pins[h.pin];
        if (h.comp >= 0 && (!p.split || h.comp >= pinComponentCount(p.type))) return nullptr;
        return &p;
    }

    // Wires attached to exactly this slot (a component, or the whole pin).
    std::vector<FlowWire> slotWires(const FlowPinHit& h) const {
        std::vector<FlowWire> out;
        for (const FlowWire& w : graph_->wires()) {
            const bool match = h.input
                ? (w.targetNode == h.node && w.targetPin == h.pin && w.targetComp == h.comp)
                : (w.sourceNode == h.node && w.sourcePin == h.pin && w.sourceComp == h.comp);
            if (match) out.push_back(w);
        }
        return out;
    }

    static bool sameWire(const FlowWire& a, const FlowWire& b) {
        return a.sourceNode == b.sourceNode && a.sourcePin == b.sourcePin && a.targetNode == b.targetNode &&
               a.targetPin == b.targetPin && a.sourceComp == b.sourceComp && a.targetComp == b.targetComp;
    }
    static bool removeWire(FlowGraph& g, const FlowWire& w) {
        return g.removeComponentWire(w.sourceNode, w.sourcePin, w.sourceComp, w.targetNode, w.targetPin, w.targetComp);
    }
    // Breaking the last link of an orphaned pin removes the pin too.
    void dropBareOrphan(FlowGraph& g, const FlowPinHit& h) const {
        const FlowPin* p = pinOf(h);
        if (!p || !p->orphaned) return;
        const bool wired = h.input ? g.isInputConnected(h.node, h.pin) : g.isOutputConnected(h.node, h.pin);
        if (!wired) h.input ? g.removeInputPin(h.node, h.pin) : g.removeOutputPin(h.node, h.pin);
    }

    std::string nodeCaption(int index) const {
        const FlowNode* n = graph_->node(index);
        if (!n) return "?";
        if (n->label.empty() || n->label == n->type) return n->type;
        return n->label + " (" + n->type + ")";
    }
    std::string slotCaption(int index, int pin, int comp, bool input) const {
        const FlowPin* p = pinOf({index, pin, comp, input});
        std::string s = nodeCaption(index) + "." + (p ? p->name : "?");
        if (p && comp >= 0) s += std::string(".") + pinComponentName(p->type, comp);
        return s;
    }
    std::string otherEndCaption(const FlowWire& w, bool fromInput) const {
        return fromInput ? slotCaption(w.sourceNode, w.sourcePin, w.sourceComp, false)
                         : slotCaption(w.targetNode, w.targetPin, w.targetComp, true);
    }

    void describeLinks(std::ostringstream& os, const FlowPinHit& h, const std::string& value) const {
        const std::vector<FlowWire> links = slotWires(h);
        if (links.empty()) { if (!value.empty()) os << " = " << value; return; }
        if (h.input) { os << "  <- " << otherEndCaption(links[0], true); return; }
        if (links.size() == 1) os << "  -> " << otherEndCaption(links[0], false);
        else os << "  -> " << links.size() << " links";
    }

    float textWidth(const std::string& s) const { return static_cast<float>(s.size()) * style_.charWidth; }

    static std::string pad(const std::string& s, std::size_t w) {
        return s.size() >= w ? s + " " : s + std::string(w - s.size(), ' ');
    }
    static std::string trimFloat(float v) {
        std::ostringstream os;
        os << v;
        return os.str();
    }
    static bool sameValue(const FlowPin& a, const FlowPin& b) {
        switch (a.effectiveType()) {
        case PinType::Float:  return a.floatValue == b.floatValue;
        case PinType::Int:    return a.intValue == b.intValue;
        case PinType::Bool:   return a.boolValue == b.boolValue;
        case PinType::String: return a.stringValue == b.stringValue;
        case PinType::Vec2:   return a.vec2Value == b.vec2Value;
        case PinType::Vec3:
            return a.vec3Value.x == b.vec3Value.x && a.vec3Value.y == b.vec3Value.y && a.vec3Value.z == b.vec3Value.z;
        case PinType::Vec4:
            return a.vec4Value.x == b.vec4Value.x && a.vec4Value.y == b.vec4Value.y &&
                   a.vec4Value.z == b.vec4Value.z && a.vec4Value.w == b.vec4Value.w;
        default:              return true;
        }
    }
    static float segmentDistance(Vec2 p, Vec2 a, Vec2 b) {
        const Vec2 ab = b - a;
        const float len2 = ab.x * ab.x + ab.y * ab.y;
        float t = len2 > 0 ? ((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / len2 : 0.0f;
        t = std::max(0.0f, std::min(1.0f, t));
        return (p - (a + ab * t)).length();
    }

    const FlowGraph* graph_;
    FlowCanvasStyle style_;
};

} // namespace fm
