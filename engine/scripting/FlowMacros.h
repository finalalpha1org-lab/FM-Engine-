// ============================================================================
// FM Engine — FM Flow: macros and shared function / macro libraries
// ----------------------------------------------------------------------------
// MACROS (Unreal Blueprint macros and macro libraries; node-blueprint
// sub-graphs with exec ports). A macro is a graph with ONE "MacroInputs"
// tunnel (outputs = the macro's inputs) and ONE "MacroOutputs" tunnel
// (inputs = the macro's outputs). Both sides may have any number of exec
// and data pins: a macro can have several exec inputs/outputs (e.g. a
// Gate macro with Open/Close/Enter in and Exit out), which functions
// cannot.
//
// A macro is INLINED, not called: FlowGraph::compile() / expandMacros()
// replace each "MacroInstance" node with a private copy of the body. This
// is what Unreal's compiler does (FKismetCompilerContext::ExpandTunnelsAndMacros),
// and it is why macros, unlike functions, may contain latent nodes (Delay)
// and keep per-instance state (DoOnce, Gate, loop counters): after
// expansion they are ordinary nodes of the running graph.
//
// The instance and the two body tunnels are replaced by pass-through
// nodes rather than spliced wires:
//   MacroExecTunnel   exec pins only; entering exec input k fires exec
//                     output k (FlowContext::execInput).
//   MacroDataTunnel   data pins only, PURE: output k = input k, evaluated
//                     on demand. A macro's data input is therefore
//                     re-evaluated at every use inside the body (Unreal
//                     semantics), split pins / component wires and int<->
//                     float conversion keep working unchanged, and the
//                     instance's unconnected input defaults live on.
// Macro LOCAL variables (Unreal "Local Integer" etc.) are per instance:
// Get/Set variable nodes of the body that name a declared local are
// renamed to "__macro.<instanceId>.<name>" and the local is declared as a
// graph variable with its default.
// Expansion is recursive (macros using macros), refuses recursive macros,
// and records for every compiled node the chain of node ids it came from
// (MacroExpansion::origin) so debuggers map traces back to the source.
// Function bodies that use macros are expanded when the function frame is
// built (FlowFunctions.h); a macro with a latent node inside a FUNCTION is
// reported by validateMacros() and fails at run time, as in Unreal.
//
// LIBRARIES (Unreal Blueprint Function Libraries + Macro Libraries,
// Orchestrator autoload scripts). A FlowLibrary is a named, shareable
// container of functions and macros (its own FlowGraph with no top-level
// nodes). Graphs attach libraries with FlowGraph::addLibrary(); call nodes
// and macro instances resolve names in scope order: the graph itself, then
// its libraries in attach order (or one explicit library). A library
// function's body runs in the LIBRARY's scope, so it can call the
// library's private helpers and the libraries attached to it, never the
// caller's own functions. Renaming in a library leaves a redirect so
// graphs follow the rename on syncLibraries(), which also reconstructs
// call nodes / instances after signature changes (wires survive by pin
// name). Documents store library NAMES; FlowLibraryRegistry resolves them
// on load and unknown names are kept and reported, never dropped.
//
// This header is included at the end of Flow.h (after FlowFunctions.h).
// ============================================================================
#pragma once

#include "scripting/Flow.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// FlowMacro
// ============================================================================
struct FlowMacro {
    std::string name;
    std::string description;
    std::string category;
    bool isPrivate = false;            // library macros: usable only inside the library
    std::vector<FlowPin> inputs;       // exec and data pins (Inputs tunnel outputs)
    std::vector<FlowPin> outputs;      // exec and data pins (Outputs tunnel inputs)
    std::vector<FlowVariable> locals;  // per-instance variables
    FlowGraph graph;                   // body

    int inputsNode() const { return single("MacroInputs"); }
    int outputsNode() const { return single("MacroOutputs"); }
    void declareLocal(const std::string& n, const FlowPin& def) {
        FlowVariable v{def, ""};
        v.value.name = n;
        for (auto& l : locals) if (l.value.name == n) { l = v; return; }
        locals.push_back(v);
    }
    bool isLocal(const std::string& n) const {
        for (const auto& l : locals) if (l.value.name == n) return true;
        return false;
    }

private:
    int single(const char* type) const {
        const auto v = graph.findNodesByType(type);
        return v.size() == 1 ? v.front() : -1;
    }
};

// ============================================================================
// FlowLibrary + registry
// ============================================================================
class FlowLibrary {
public:
    explicit FlowLibrary(std::string name = "") : name_(std::move(name)) { graph_.libraryOwner_ = this; }
    FlowLibrary(const FlowLibrary&) = delete;
    FlowLibrary& operator=(const FlowLibrary&) = delete;
    ~FlowLibrary() { graph_.libraryOwner_ = nullptr; }

    const std::string& name() const { return name_; }
    std::string description;

    FlowGraph& graph() { return graph_; }
    const FlowGraph& graph() const { return graph_; }
    // Bumps on every signature / function / macro list change (what
    // FlowGraph::syncLibraries() compares).
    unsigned revision() const { return graph_.revision(); }

    FlowFunction* addFunction(const std::string& n, const std::vector<FlowPin>& params = {},
                              const std::vector<FlowPin>& returns = {}, bool pure = false) {
        return graph_.addFunction(n, params, returns, pure);
    }
    FlowMacro* addMacro(const std::string& n, const std::vector<FlowPin>& ins = {},
                        const std::vector<FlowPin>& outs = {}) {
        return graph_.addMacro(n, ins, outs);
    }
    std::vector<std::string> validate() const { return graph_.validate(); }

    static constexpr int kFormatVersion = 1;
    JsonValue toJson() const {
        std::vector<std::pair<std::string, JsonValue>> kv = {
            {"flowLibrary", JsonValue::makeNumber(kFormatVersion)},
            {"name", JsonValue::makeString(name_)},
        };
        if (!description.empty()) kv.emplace_back("description", JsonValue::makeString(description));
        kv.emplace_back("graph", graph_.toJson());
        return JsonValue::makeObject(std::move(kv));
    }
    // Refuses non-library documents and newer formats (graph left intact).
    bool fromJson(const JsonValue& j) {
        if (j.type() != JsonValue::Type::Object) return false;
        const JsonValue* v = j.find("flowLibrary");
        if (!v || v->type() != JsonValue::Type::Number || v->asNumber() > kFormatVersion) return false;
        const JsonValue* g = j.find("graph");
        if (!g) return false;
        FlowGraph probe;
        if (!probe.fromJson(*g)) return false;
        if (!graph_.fromJson(*g)) return false;
        if (const JsonValue* n = j.find("name")) name_ = n->asString();
        description.clear();
        if (const JsonValue* d = j.find("description")) description = d->asString();
        return true;
    }
    std::string serialize() const { return serializeJson(toJson()); }
    bool deserialize(const std::string& text) {
        JsonValue j;
        return parseJson(text, j) && fromJson(j);
    }

private:
    std::string name_;
    FlowGraph graph_;
};

inline const std::string& flowLibraryName(const FlowLibrary& l) { return l.name(); }

// Process-wide name -> library table used when documents are loaded
// (Unreal: libraries are assets found by path; Orchestrator: autoloads).
class FlowLibraryRegistry {
public:
    static bool add(std::shared_ptr<FlowLibrary> lib) {
        if (!lib || lib->name().empty()) return false;
        table()[lib->name()] = std::move(lib);
        return true;
    }
    static std::shared_ptr<FlowLibrary> find(const std::string& name) {
        auto it = table().find(name);
        return it == table().end() ? nullptr : it->second;
    }
    static bool remove(const std::string& name) { return table().erase(name) > 0; }
    static void clear() { table().clear(); }
    static std::vector<std::string> names() {
        std::vector<std::string> r;
        for (const auto& e : table()) r.push_back(e.first);
        return r;
    }

private:
    static std::map<std::string, std::shared_ptr<FlowLibrary>>& table() {
        static std::map<std::string, std::shared_ptr<FlowLibrary>> t;
        return t;
    }
};

// ============================================================================
// Nodes
// ============================================================================
namespace flow_macro_detail {
inline std::string macroOf(const FlowNode& n) {
    if (n.params.type() != JsonValue::Type::Object) return "";
    if (const JsonValue* f = n.params.find("macro")) return f->asString();
    return "";
}
inline JsonValue macroParams(const std::string& name, const std::string& library = "") {
    if (library.empty()) return JsonValue::makeObject({{"macro", JsonValue::makeString(name)}});
    return JsonValue::makeObject({{"macro", JsonValue::makeString(name)}, {"library", JsonValue::makeString(library)}});
}
inline bool isMacroNodeType(const std::string& t) {
    return t == "MacroInstance" || t == "MacroInputs" || t == "MacroOutputs";
}
inline bool isTunnelType(const std::string& t) { return t == "MacroExecTunnel" || t == "MacroDataTunnel"; }
inline FlowPin cleanPin(const FlowPin& p) { return flow_fn_detail::cleanPin(p); }
inline int failUnexpanded(FlowContext& ctx, const FlowNode& n) {
    ctx.error = n.type == "MacroInstance"
                    ? "macro '" + macroOf(n) + "' was not expanded: run the graph returned by FlowGraph::compile()"
                    : "macro tunnel '" + n.label + "' cannot run outside an expanded macro";
    return FlowNode::kNoOutput | FlowNode::kStepExit;
}
// Variable nodes whose String input "name" names a blackboard key.
inline bool isVariableNode(const std::string& t) {
    static const char* kTypes[] = {"GetVar", "SetVar", "GetVariable", "SetVariable", "GetBool",
                                   "SetBool", "GetString", "SetString", "GetVec3", "SetVec3"};
    for (const char* k : kTypes) if (t == k) return true;
    return false;
}
inline bool validMacroSignature(const std::vector<FlowPin>& pins, std::string* why) {
    std::set<std::string> seen;
    for (const auto& p : pins) {
        if (p.name.empty()) { if (why) *why = "empty pin name"; return false; }
        if (p.type == PinType::None) { if (why) *why = "pin '" + p.name + "' has no type"; return false; }
        if (!seen.insert(p.name).second) { if (why) *why = "duplicate pin '" + p.name + "'"; return false; }
    }
    return true;
}
inline bool sameLayout(const std::vector<FlowPin>& live, const std::vector<FlowPin>& sig) {
    std::size_t k = 0;
    for (const auto& p : live) {
        if (p.orphaned) continue;
        if (k >= sig.size() || sig[k].name != p.name || sig[k].type != p.type) return false;
        ++k;
    }
    return k == sig.size();
}
} // namespace flow_macro_detail

// Macro body: start tunnel (outputs = macro inputs).
class MacroInputsNode : public FlowNode {
public:
    explicit MacroInputsNode(const std::string& macro = "") {
        type = "MacroInputs";
        label = "Inputs";
        params = flow_macro_detail::macroParams(macro);
    }
    std::string macroName() const { return flow_macro_detail::macroOf(*this); }
    void execute(FlowContext& ctx) override { flow_macro_detail::failUnexpanded(ctx, *this); }
    int step(FlowContext& ctx, StartMode) override { return flow_macro_detail::failUnexpanded(ctx, *this); }
    bool allocatePins(const FlowGraph& library, std::vector<FlowPin>& ins, std::vector<FlowPin>& outs) const override {
        const FlowMacro* m = library.findMacro(macroName());
        if (!m) return false;
        ins.clear();
        outs.clear();
        for (const auto& p : m->inputs) outs.push_back(flow_macro_detail::cleanPin(p));
        return true;
    }
};

// Macro body: end tunnel (inputs = macro outputs).
class MacroOutputsNode : public FlowNode {
public:
    explicit MacroOutputsNode(const std::string& macro = "") {
        type = "MacroOutputs";
        label = "Outputs";
        params = flow_macro_detail::macroParams(macro);
    }
    std::string macroName() const { return flow_macro_detail::macroOf(*this); }
    void execute(FlowContext& ctx) override { flow_macro_detail::failUnexpanded(ctx, *this); }
    int step(FlowContext& ctx, StartMode) override { return flow_macro_detail::failUnexpanded(ctx, *this); }
    bool allocatePins(const FlowGraph& library, std::vector<FlowPin>& ins, std::vector<FlowPin>& outs) const override {
        const FlowMacro* m = library.findMacro(macroName());
        if (!m) return false;
        ins.clear();
        outs.clear();
        for (const auto& p : m->outputs) ins.push_back(flow_macro_detail::cleanPin(p));
        return true;
    }
};

// Use of a macro in a graph (Unreal K2Node_MacroInstance).
class MacroInstanceNode : public FlowNode {
public:
    explicit MacroInstanceNode(const std::string& macro = "") {
        type = "MacroInstance";
        label = macro.empty() ? "Macro" : macro;
        params = flow_macro_detail::macroParams(macro);
    }
    std::string macroName() const { return flow_macro_detail::macroOf(*this); }
    std::string libraryName() const { return flow_fn_detail::libraryOf(*this); }
    void execute(FlowContext& ctx) override { flow_macro_detail::failUnexpanded(ctx, *this); }
    int step(FlowContext& ctx, StartMode) override { return flow_macro_detail::failUnexpanded(ctx, *this); }
    bool allocatePins(const FlowGraph& library, std::vector<FlowPin>& ins, std::vector<FlowPin>& outs) const override {
        const FlowMacro* m = library.resolveMacro(macroName(), libraryName()).macro.get();
        if (!m) return false;
        ins.clear();
        outs.clear();
        for (const auto& p : m->inputs) ins.push_back(flow_macro_detail::cleanPin(p));
        for (const auto& p : m->outputs) outs.push_back(flow_macro_detail::cleanPin(p));
        return true;
    }
};

// Compiled graphs only: exec input k -> exec output k.
class MacroExecTunnelNode : public FlowNode {
public:
    MacroExecTunnelNode() { type = "MacroExecTunnel"; label = "Tunnel"; }
    void execute(FlowContext&) override {}
    int step(FlowContext& ctx, StartMode) override {
        int execOuts = 0;
        for (const auto& o : outputs) if (o.type == PinType::Exec) ++execOuts;
        return ctx.execInput >= 0 && ctx.execInput < execOuts ? ctx.execInput : kNoOutput;
    }
};

// Compiled graphs only: pure pass-through, output k = input k.
class MacroDataTunnelNode : public FlowNode {
public:
    MacroDataTunnelNode() { type = "MacroDataTunnel"; label = "Tunnel"; }
    void execute(FlowContext&) override {
        const std::size_t n = std::min(inputs.size(), outputs.size());
        for (std::size_t i = 0; i < n; ++i) copyPinValue(inputs[i], outputs[i]);
    }
};

inline std::unique_ptr<FlowNode> createFlowMacroNode(const std::string& type) {
    if (type == "MacroInstance")   return std::make_unique<MacroInstanceNode>();
    if (type == "MacroInputs")     return std::make_unique<MacroInputsNode>();
    if (type == "MacroOutputs")    return std::make_unique<MacroOutputsNode>();
    if (type == "MacroExecTunnel") return std::make_unique<MacroExecTunnelNode>();
    if (type == "MacroDataTunnel") return std::make_unique<MacroDataTunnelNode>();
    return nullptr;
}

// ============================================================================
// Graph enumeration (declared in FlowFunctions.h)
// ============================================================================
inline std::vector<FlowGraph*> flow_fn_detail::allGraphs(FlowGraph& root) {
    std::vector<FlowGraph*> r{&root};
    for (const auto& f : root.functions()) r.push_back(&f->graph);
    for (const auto& m : root.macros()) r.push_back(&m->graph);
    return r;
}
inline std::vector<const FlowGraph*> flow_fn_detail::allGraphs(const FlowGraph& root) {
    std::vector<const FlowGraph*> r{&root};
    for (const auto& f : root.functions()) r.push_back(&f->graph);
    for (const auto& m : root.macros()) r.push_back(&m->graph);
    return r;
}
inline std::vector<std::pair<const FlowGraph*, std::string>> flow_fn_detail::namedGraphs(const FlowGraph& root) {
    std::vector<std::pair<const FlowGraph*, std::string>> r{{&root, "graph"}};
    for (const auto& f : root.functions()) r.emplace_back(&f->graph, "function '" + f->name + "'");
    for (const auto& m : root.macros()) r.emplace_back(&m->graph, "macro '" + m->name + "'");
    return r;
}

// ============================================================================
// Resolution and libraries
// ============================================================================
namespace flow_macro_detail {
inline std::string follow(const std::map<std::string, std::string>& redirects, std::string name) {
    for (int hop = 0; hop < 16; ++hop) {
        auto it = redirects.find(name);
        if (it == redirects.end()) break;
        name = it->second;
    }
    return name;
}
} // namespace flow_macro_detail

inline FlowGraph::ResolvedFunction FlowGraph::resolveFunction(const std::string& name, const std::string& library) const {
    ResolvedFunction r;
    auto own = [&](const FlowGraph& g, bool external, FlowLibrary* lib) {
        std::string n = name;
        auto f = g.functionPtr(n);
        if (!f && lib) {  // renamed inside the library
            n = flow_macro_detail::follow(g.functionRedirects_, name);
            f = g.functionPtr(n);
        }
        if (!f || (external && f->isPrivate)) return false;
        r.fn = f;
        r.owner = const_cast<FlowGraph*>(&g);
        r.library = lib;
        r.name = n;
        return true;
    };
    if (!library.empty()) {
        if (libraryOwner_ && libraryOwner_->name() == library) { own(*this, false, libraryOwner_); return r; }
        // Explicit binding: privacy is an authoring rule checked by
        // validate()/add*(), so expanded library macros can still reach
        // their library's private helpers.
        if (FlowLibrary* l = findLibrary(library)) own(l->graph(), false, l);
        return r;
    }
    if (own(*this, false, libraryOwner_)) return r;
    for (const auto& l : libraries_)
        if (l && own(l->graph(), true, l.get())) return r;
    return r;
}

inline FlowGraph::ResolvedMacro FlowGraph::resolveMacro(const std::string& name, const std::string& library) const {
    ResolvedMacro r;
    auto own = [&](const FlowGraph& g, bool external, FlowLibrary* lib) {
        std::string n = name;
        std::shared_ptr<FlowMacro> m;
        auto find = [&](const std::string& k) {
            for (const auto& x : g.macros_) if (x->name == k) return x;
            return std::shared_ptr<FlowMacro>();
        };
        m = find(n);
        if (!m && lib) {
            n = flow_macro_detail::follow(g.macroRedirects_, name);
            m = find(n);
        }
        if (!m || (external && m->isPrivate)) return false;
        r.macro = m;
        r.owner = const_cast<FlowGraph*>(&g);
        r.library = lib;
        r.name = n;
        return true;
    };
    if (!library.empty()) {
        if (libraryOwner_ && libraryOwner_->name() == library) { own(*this, false, libraryOwner_); return r; }
        // Explicit binding: privacy is an authoring rule checked by
        // validate()/add*(), so expanded library macros can still reach
        // their library's private helpers.
        if (FlowLibrary* l = findLibrary(library)) own(l->graph(), false, l);
        return r;
    }
    if (own(*this, false, libraryOwner_)) return r;
    for (const auto& l : libraries_)
        if (l && own(l->graph(), true, l.get())) return r;
    return r;
}

inline bool FlowGraph::addLibrary(std::shared_ptr<FlowLibrary> library) {
    if (!library || library->name().empty() || &library->graph() == this) return false;
    if (libraryOwner_ && libraryOwner_->name() == library->name()) return false;
    for (const auto& l : libraries_) if (l && l->name() == library->name()) return false;
    missingLibraries_.erase(std::remove(missingLibraries_.begin(), missingLibraries_.end(), library->name()),
                            missingLibraries_.end());
    librarySeen_[library->name()] = library->revision();
    libraries_.push_back(std::move(library));
    ++revision_;
    return true;
}

inline bool FlowGraph::removeLibrary(const std::string& name) {
    auto it = std::find_if(libraries_.begin(), libraries_.end(),
                           [&](const std::shared_ptr<FlowLibrary>& l) { return l && l->name() == name; });
    const auto mit = std::find(missingLibraries_.begin(), missingLibraries_.end(), name);
    if (it == libraries_.end() && mit == missingLibraries_.end()) return false;
    if (it != libraries_.end()) libraries_.erase(it);
    if (mit != missingLibraries_.end()) missingLibraries_.erase(mit);
    librarySeen_.erase(name);
    ++revision_;
    return true;
}

namespace flow_macro_detail {
inline FlowLibrary* findLibraryRec(const FlowGraph& g, const std::string& name, std::set<const FlowGraph*>& seen) {
    if (!seen.insert(&g).second) return nullptr;
    for (const auto& l : g.libraries()) if (l && l->name() == name) return l.get();
    for (const auto& l : g.libraries())
        if (l)
            if (FlowLibrary* f = findLibraryRec(l->graph(), name, seen)) return f;
    return nullptr;
}
} // namespace flow_macro_detail

// Attached libraries first, then (transitively) the libraries they attach,
// so references bound inside a library keep resolving from any graph.
inline FlowLibrary* FlowGraph::findLibrary(const std::string& name) const {
    std::set<const FlowGraph*> seen;
    return flow_macro_detail::findLibraryRec(*this, name, seen);
}

inline int FlowGraph::relinkLibraries() {
    int n = 0;
    const std::vector<std::string> missing = missingLibraries_;
    for (const auto& name : missing)
        if (auto lib = FlowLibraryRegistry::find(name)) n += addLibrary(lib) ? 1 : 0;
    return n;
}

inline int FlowGraph::syncLibraries() {
    using namespace flow_fn_detail;
    using flow_macro_detail::macroOf;
    relinkLibraries();
    int refreshed = 0;
    for (FlowGraph* g : allGraphs(*this)) {
        for (int i = 0; i < g->nodeCount(); ++i) {
            FlowNode* n = g->node(i);
            const bool call = n->type == "CallFunction";
            const bool inst = n->type == "MacroInstance";
            if (!call && !inst) continue;
            const std::string name = call ? functionOf(*n) : macroOf(*n);
            const std::string lib = libraryOf(*n);
            FlowLibrary* from = nullptr;
            std::string resolved;
            if (call) {
                const ResolvedFunction r = resolveFunction(name, lib);
                from = r.library;
                resolved = r.name;
            } else {
                const ResolvedMacro r = resolveMacro(name, lib);
                from = r.library;
                resolved = r.name;
            }
            if (!from || from == libraryOwner_) continue;
            bool changed = false;
            if (resolved != name) {  // follow a rename
                n->params = call ? functionParams(resolved, lib) : flow_macro_detail::macroParams(resolved, lib);
                if (n->label == name) n->label = resolved;
                changed = true;
            }
            auto seen = librarySeen_.find(from->name());
            if (changed || seen == librarySeen_.end() || seen->second != from->revision()) {
                g->reconstructNode(i, this);
                ++refreshed;
            }
        }
    }
    for (const auto& l : libraries_) if (l) librarySeen_[l->name()] = l->revision();
    return refreshed;
}

// ============================================================================
// Macro definitions
// ============================================================================
inline FlowMacro* FlowGraph::findMacro(const std::string& name) {
    for (auto& m : macros_) if (m->name == name) return m.get();
    return nullptr;
}
inline const FlowMacro* FlowGraph::findMacro(const std::string& name) const {
    for (const auto& m : macros_) if (m->name == name) return m.get();
    return nullptr;
}
inline std::vector<std::string> FlowGraph::macroNames() const {
    std::vector<std::string> r;
    for (const auto& m : macros_) r.push_back(m->name);
    return r;
}

inline FlowMacro* FlowGraph::addMacro(const std::string& name, const std::vector<FlowPin>& inputs,
                                      const std::vector<FlowPin>& outputs) {
    using namespace flow_macro_detail;
    if (!flow_fn_detail::validFunctionName(name) || findMacro(name)) return nullptr;
    if (!validMacroSignature(inputs, nullptr) || !validMacroSignature(outputs, nullptr)) return nullptr;
    auto m = std::make_shared<FlowMacro>();
    m->name = name;
    for (const auto& p : inputs) m->inputs.push_back(cleanPin(p));
    for (const auto& p : outputs) m->outputs.push_back(cleanPin(p));
    macros_.push_back(m);
    ++revision_;
    auto in = std::make_unique<MacroInputsNode>(name);
    auto out = std::make_unique<MacroOutputsNode>(name);
    std::vector<FlowPin> ins, outs;
    in->allocatePins(*this, ins, outs);
    in->inputs = ins;
    in->outputs = outs;
    out->allocatePins(*this, ins, outs);
    out->inputs = ins;
    out->outputs = outs;
    out->position = Vec2{400, 0};
    const int a = m->graph.addNode(std::move(in));
    const int b = m->graph.addNode(std::move(out));
    // Pre-wire the first exec input to the first exec output (Unreal
    // creates both tunnels; an empty macro then passes execution through).
    int ei = -1, eo = -1;
    for (int k = 0; k < static_cast<int>(m->inputs.size()) && ei < 0; ++k)
        if (m->inputs[k].type == PinType::Exec) ei = k;
    for (int k = 0; k < static_cast<int>(m->outputs.size()) && eo < 0; ++k)
        if (m->outputs[k].type == PinType::Exec) eo = k;
    if (ei >= 0 && eo >= 0) m->graph.addWire(a, ei, b, eo);
    return m.get();
}

inline int FlowGraph::addMacroInstance(const std::string& name, Vec2 position, const std::string& library) {
    return addMacroInstanceIn(*this, name, position, library);
}

inline int FlowGraph::addMacroInstanceIn(FlowGraph& body, const std::string& name, Vec2 position,
                                         const std::string& library) {
    const ResolvedMacro r = resolveMacro(name, library);
    if (!r.macro) return -1;
    if (r.macro->isPrivate && r.library && r.library != libraryOwner_) return -1;  // private to its library
    auto n = std::make_unique<MacroInstanceNode>(r.name);
    if (r.library && r.library != libraryOwner_)
        n->params = flow_macro_detail::macroParams(r.name, r.library->name());
    std::vector<FlowPin> ins, outs;
    n->allocatePins(*this, ins, outs);
    n->inputs = ins;
    n->outputs = outs;
    n->position = position;
    return body.addNode(std::move(n));
}

inline int FlowGraph::macroInstanceCount(const std::string& name) const {
    int n = 0;
    for (const FlowGraph* g : flow_fn_detail::allGraphs(*this))
        for (int i : g->findNodesByType("MacroInstance"))
            if (flow_macro_detail::macroOf(*g->node(i)) == name) ++n;
    return n;
}

inline bool FlowGraph::hasMacroInstances() const {
    for (const auto& n : nodes_) if (n->type == "MacroInstance") return true;
    return false;
}

inline bool FlowGraph::removeMacro(const std::string& name, bool removeInstances) {
    auto it = std::find_if(macros_.begin(), macros_.end(),
                           [&](const std::shared_ptr<FlowMacro>& m) { return m->name == name; });
    if (it == macros_.end()) return false;
    macros_.erase(it);
    ++revision_;
    if (!removeInstances) return true;
    for (FlowGraph* g : flow_fn_detail::allGraphs(*this))
        for (int i = g->nodeCount() - 1; i >= 0; --i) {
            const FlowNode* n = g->node(i);
            if (n->type == "MacroInstance" && flow_macro_detail::macroOf(*n) == name &&
                flow_fn_detail::libraryOf(*n).empty())
                g->removeNode(i);
        }
    return true;
}

inline bool FlowGraph::renameMacro(const std::string& from, const std::string& to) {
    FlowMacro* m = findMacro(from);
    if (!m || !flow_fn_detail::validFunctionName(to) || (from != to && findMacro(to))) return false;
    m->name = to;
    if (libraryOwner_ && from != to) {
        for (auto& r : macroRedirects_) if (r.second == from) r.second = to;
        macroRedirects_.erase(to);
        macroRedirects_[from] = to;
    }
    for (FlowGraph* g : flow_fn_detail::allGraphs(*this)) {
        for (int i = 0; i < g->nodeCount(); ++i) {
            FlowNode* n = g->node(i);
            if (!flow_macro_detail::isMacroNodeType(n->type) || flow_macro_detail::macroOf(*n) != from) continue;
            if (!flow_fn_detail::libraryOf(*n).empty()) continue;
            n->params = flow_macro_detail::macroParams(to);
            if (n->label == from) n->label = to;
        }
        ++g->revision_;
    }
    ++revision_;
    return true;
}

inline FlowGraph::ReconstructReport FlowGraph::setMacroSignature(const std::string& name,
                                                                 const std::vector<FlowPin>& inputs,
                                                                 const std::vector<FlowPin>& outputs) {
    using namespace flow_macro_detail;
    ReconstructReport total;
    FlowMacro* m = findMacro(name);
    std::string why;
    if (!m) { total.messages.push_back("unknown macro '" + name + "'"); return total; }
    if (!validMacroSignature(inputs, &why) || !validMacroSignature(outputs, &why)) {
        total.messages.push_back("invalid signature: " + why);
        return total;
    }
    std::vector<FlowPin> ni, no;
    for (const auto& p : inputs) ni.push_back(cleanPin(p));
    for (const auto& p : outputs) no.push_back(cleanPin(p));
    m->inputs = std::move(ni);
    m->outputs = std::move(no);
    ++revision_;
    total.ok = true;
    for (FlowGraph* g : flow_fn_detail::allGraphs(*this)) {
        for (int i = 0; i < g->nodeCount(); ++i) {
            const FlowNode* n = g->node(i);
            if (!isMacroNodeType(n->type) || macroOf(*n) != name) continue;
            const bool tunnel = n->type != "MacroInstance";
            if (tunnel && g != &m->graph) continue;
            if (!tunnel && !flow_fn_detail::libraryOf(*n).empty()) continue;
            flow_fn_detail::merge(total, g->reconstructNode(i, this));
        }
    }
    return total;
}

// ============================================================================
// Validation
// ============================================================================
namespace flow_macro_detail {
inline bool isLatentType(const std::string& t) { return t == "ExecDelay" || t == "Delay"; }

// Does macro `m` (resolved in `scope`) contain a latent node, directly or
// through nested macros?
inline bool macroIsLatent(const FlowGraph& scope, const FlowMacro& m, int depth = 0) {
    if (depth > 32) return false;
    for (int i = 0; i < m.graph.nodeCount(); ++i) {
        const FlowNode* n = m.graph.node(i);
        if (isLatentType(n->type)) return true;
        if (n->type == "MacroInstance") {
            const auto r = scope.resolveMacro(macroOf(*n), flow_fn_detail::libraryOf(*n));
            if (r.macro && macroIsLatent(*r.owner, *r.macro, depth + 1)) return true;
        }
    }
    return false;
}
// Can macro `m` reach macro `target` through its instances?
inline bool macroReaches(const FlowGraph& scope, const FlowMacro& m, const FlowMacro* target,
                         std::set<const FlowMacro*>& visiting) {
    if (!visiting.insert(&m).second) return false;
    for (int i = 0; i < m.graph.nodeCount(); ++i) {
        const FlowNode* n = m.graph.node(i);
        if (n->type != "MacroInstance") continue;
        const auto r = scope.resolveMacro(macroOf(*n), flow_fn_detail::libraryOf(*n));
        if (!r.macro) continue;
        if (r.macro.get() == target) return true;
        if (macroReaches(*r.owner, *r.macro, target, visiting)) return true;
    }
    return false;
}
} // namespace flow_macro_detail

inline std::vector<std::string> FlowGraph::validateMacros() const {
    using namespace flow_macro_detail;
    std::vector<std::string> errors;
    for (const auto& name : missingLibraries_) errors.push_back("library '" + name + "' is not registered");
    for (const auto& m : macros_) {
        const std::string where = "macro '" + m->name + "'";
        const auto ins = m->graph.findNodesByType("MacroInputs");
        const auto outs = m->graph.findNodesByType("MacroOutputs");
        if (ins.size() != 1) errors.push_back(where + ": needs exactly one Inputs node (has " + std::to_string(ins.size()) + ")");
        if (outs.size() != 1) errors.push_back(where + ": needs exactly one Outputs node (has " + std::to_string(outs.size()) + ")");
        for (int i = 0; i < m->graph.nodeCount(); ++i) {
            const FlowNode* n = m->graph.node(i);
            if ((n->type == "MacroInputs" || n->type == "MacroOutputs") && macroOf(*n) != m->name)
                errors.push_back(where + ": " + n->type + " belongs to '" + macroOf(*n) + "'");
            if (n->type == "FunctionEntry" || n->type == "FunctionResult")
                errors.push_back(where + ": " + n->type + " is not allowed in a macro");
        }
        if (ins.size() == 1 && !sameLayout(m->graph.node(ins[0])->outputs, m->inputs))
            errors.push_back(where + ": Inputs node is out of date");
        if (outs.size() == 1 && !sameLayout(m->graph.node(outs[0])->inputs, m->outputs))
            errors.push_back(where + ": Outputs node is out of date");
        std::set<const FlowMacro*> visiting;
        if (macroReaches(*this, *m, m.get(), visiting))
            errors.push_back(where + ": is recursive (a macro cannot contain itself)");
    }
    for (const auto& gw : flow_fn_detail::namedGraphs(*this)) {
        const FlowGraph* g = gw.first;
        const bool inFunction = gw.second.rfind("function ", 0) == 0;
        for (int i = 0; i < g->nodeCount(); ++i) {
            const FlowNode* n = g->node(i);
            if (n->type != "MacroInstance") continue;
            const std::string lib = flow_fn_detail::libraryOf(*n);
            const auto r = resolveMacro(macroOf(*n), lib);
            if (!r.macro) {
                errors.push_back(gw.second + ": instance of unknown macro '" + macroOf(*n) + "'" +
                                 (lib.empty() ? std::string() : " in library '" + lib + "'"));
                continue;
            }
            if (r.macro->isPrivate && r.library && r.library != libraryOwner_)
                errors.push_back(gw.second + ": macro '" + r.name + "' is private to library '" + r.library->name() + "'");
            if (!sameLayout(n->inputs, r.macro->inputs) || !sameLayout(n->outputs, r.macro->outputs))
                errors.push_back(gw.second + ": instance of macro '" + r.name + "' is out of date (refresh it)");
            if (inFunction && macroIsLatent(*r.owner, *r.macro))
                errors.push_back(gw.second + ": macro '" + r.name +
                                 "' contains a latent node and cannot be used in a function");
        }
    }
    return errors;
}

inline std::vector<std::string> FlowGraph::validate() const {
    std::vector<std::string> e = validateFunctions();
    std::vector<std::string> m = validateMacros();
    e.insert(e.end(), m.begin(), m.end());
    return e;
}

// ============================================================================
// Expansion
// ============================================================================
inline FlowGraph::MacroExpansion FlowGraph::expandMacros(int maxInstances) {
    return expandMacrosWith(*this, maxInstances);
}

inline FlowGraph::MacroExpansion FlowGraph::expandMacrosWith(const FlowGraph& scope, int maxInstances) {
    using namespace flow_macro_detail;
    MacroExpansion rep;
    std::map<int, std::vector<int>> origin;            // node id -> id chain
    std::map<int, std::vector<std::string>> stacks;    // node id -> enclosing macros
    for (const auto& n : nodes_) origin[n->id] = {n->id};

    for (;;) {
        int i = -1;
        for (int k = 0; k < nodeCount(); ++k)
            if (nodes_[k]->type == "MacroInstance") { i = k; break; }
        if (i < 0) break;
        if (rep.instancesExpanded >= maxInstances) {
            rep.errors.push_back("macro expansion limit (" + std::to_string(maxInstances) + " instances) reached");
            break;
        }
        const int instId = nodes_[i]->id;
        const std::string name = macroOf(*nodes_[i]);
        const std::string lib = flow_fn_detail::libraryOf(*nodes_[i]);
        auto drop = [&](const std::string& msg) {
            rep.errors.push_back(msg);
            removeNode(i);
        };
        // Instances inside expanded bodies resolve in the scope of the
        // macro that contained them (library macros use library macros).
        const ResolvedMacro rm = scope.resolveMacro(name, lib);
        if (!rm.macro) { drop("unknown macro '" + name + "'" + (lib.empty() ? "" : " in library '" + lib + "'")); continue; }
        const std::vector<std::string> stk = stacks[instId];
        if (std::find(stk.begin(), stk.end(), rm.name) != stk.end() || stk.size() >= 32) {
            drop("macro '" + rm.name + "' expands into itself (recursive macros are not allowed)");
            continue;
        }
        std::shared_ptr<FlowMacro> keep = rm.macro;
        const FlowMacro& M = *keep;
        const int bin = M.inputsNode(), bout = M.outputsNode();
        if (bin < 0 || bout < 0) { drop("macro '" + rm.name + "' needs exactly one Inputs and one Outputs node"); continue; }

        // Out-of-date instance: refresh it first (wires kept by pin name).
        if (!sameLayout(nodes_[i]->inputs, M.inputs) || !sameLayout(nodes_[i]->outputs, M.outputs)) {
            const ReconstructReport rr = reconstructNode(i, rm.owner);
            rep.messages.push_back("refreshed out-of-date instance of macro '" + rm.name + "'");
            if (!rr.ok) { drop("could not refresh instance of macro '" + rm.name + "'"); continue; }
        }

        // 1. Private copy of the body.
        const Vec2 off{nodes_[i]->position.x - M.graph.node(bin)->position.x,
                       nodes_[i]->position.y - M.graph.node(bin)->position.y};
        const std::vector<int> added = appendFromJson(M.graph.toJson(), off, /*keepIds=*/false);
        if (static_cast<int>(added.size()) != M.graph.nodeCount()) {
            for (auto it = added.rbegin(); it != added.rend(); ++it) removeNode(*it);
            drop("macro '" + rm.name + "': body failed to copy");
            continue;
        }
        const int tin = added[bin], tout = added[bout];
        std::vector<std::string> childStack = stk;
        childStack.push_back(rm.name);
        const std::string localPrefix = "__macro." + std::to_string(instId) + ".";
        for (int j = 0; j < static_cast<int>(added.size()); ++j) {
            FlowNode* n = nodes_[added[j]].get();
            std::vector<int> o = origin[instId];
            o.push_back(M.graph.node(j)->id);
            origin[n->id] = std::move(o);
            stacks[n->id] = childStack;
            // A body copied out of a library keeps the library's name
            // scope: its unqualified macro instances and function calls are
            // bound to the library they resolve to there, so the user's
            // graph can neither hijack nor hide them.
            if (rm.library) {
                if (n->type == "MacroInstance" && flow_fn_detail::libraryOf(*n).empty()) {
                    const ResolvedMacro r2 = rm.owner->resolveMacro(macroOf(*n), "");
                    if (r2.library) n->params = macroParams(r2.name, r2.library->name());
                }
                if (n->type == "CallFunction" && flow_fn_detail::libraryOf(*n).empty()) {
                    const ResolvedFunction r2 = rm.owner->resolveFunction(flow_fn_detail::functionOf(*n), "");
                    if (r2.library) n->params = flow_fn_detail::functionParams(r2.name, r2.library->name());
                }
            }
            // Per-instance locals.
            if (isVariableNode(n->type))
                for (auto& p : n->inputs)
                    if (p.name == "name" && p.type == PinType::String && M.isLocal(p.stringValue))
                        p.stringValue = localPrefix + p.stringValue;
        }
        for (const auto& l : M.locals) {
            FlowPin def = l.value;
            def.name = localPrefix + l.value.name;
            if (!findVariable(def.name)) declareVariable(def.name, def, "local of macro '" + rm.name + "'");
        }

        // 2. Tunnels. Slots follow the macro signature; pins are matched
        // by name on both the instance and the body tunnels.
        auto liveIndex = [](const std::vector<FlowPin>& pins, const std::string& n) {
            for (int k = 0; k < static_cast<int>(pins.size()); ++k)
                if (!pins[k].orphaned && pins[k].name == n) return k;
            return -1;
        };
        struct Slot { int node = -1; int pin = -1; };
        std::map<int, Slot> instIn, instOut, tinOut, toutIn;  // pin index -> slot
        auto ei = std::make_unique<MacroExecTunnelNode>();
        auto di = std::make_unique<MacroDataTunnelNode>();
        auto eo = std::make_unique<MacroExecTunnelNode>();
        auto dO = std::make_unique<MacroDataTunnelNode>();
        ei->label = rm.name + " (in)";
        di->label = rm.name + " (in)";
        eo->label = rm.name + " (out)";
        dO->label = rm.name + " (out)";
        // Placeholder node indices; patched after the nodes are added.
        enum { EI = -10, DI = -11, EO = -12, DO = -13 };
        const FlowNode& I = *nodes_[i];
        const FlowNode& TI = *nodes_[tin];
        const FlowNode& TO = *nodes_[tout];
        for (const auto& p : M.inputs) {
            const int ip = liveIndex(I.inputs, p.name), tp = liveIndex(TI.outputs, p.name);
            if (p.type == PinType::Exec) {
                const int e = static_cast<int>(ei->inputs.size());
                ei->inputs.push_back(flow_fn_detail::execPin(p.name.c_str()));
                ei->outputs.push_back(flow_fn_detail::execPin(p.name.c_str()));
                if (ip >= 0) instIn[ip] = {EI, e};
                if (tp >= 0) tinOut[tp] = {EI, e};
            } else {
                const int d = static_cast<int>(di->inputs.size());
                FlowPin in = ip >= 0 ? I.inputs[ip] : cleanPin(p);
                FlowPin out = tp >= 0 ? TI.outputs[tp] : cleanPin(p);
                in.orphaned = out.orphaned = false;
                in.type = out.type = p.type;
                di->inputs.push_back(in);
                di->outputs.push_back(out);
                if (ip >= 0) instIn[ip] = {DI, d};
                if (tp >= 0) tinOut[tp] = {DI, d};
            }
        }
        for (const auto& p : M.outputs) {
            const int ip = liveIndex(I.outputs, p.name), tp = liveIndex(TO.inputs, p.name);
            if (p.type == PinType::Exec) {
                const int e = static_cast<int>(eo->inputs.size());
                eo->inputs.push_back(flow_fn_detail::execPin(p.name.c_str()));
                eo->outputs.push_back(flow_fn_detail::execPin(p.name.c_str()));
                if (ip >= 0) instOut[ip] = {EO, e};
                if (tp >= 0) toutIn[tp] = {EO, e};
            } else {
                const int d = static_cast<int>(dO->inputs.size());
                FlowPin in = tp >= 0 ? TO.inputs[tp] : cleanPin(p);
                FlowPin out = ip >= 0 ? I.outputs[ip] : cleanPin(p);
                in.orphaned = out.orphaned = false;
                in.type = out.type = p.type;
                dO->inputs.push_back(in);
                dO->outputs.push_back(out);
                if (ip >= 0) instOut[ip] = {DO, d};
                if (tp >= 0) toutIn[tp] = {DO, d};
            }
        }
        if (I.mode == FlowNode::Mode::Disabled) ei->mode = FlowNode::Mode::Disabled;
        const Vec2 ipos = I.position;
        const int bodyInId = M.graph.node(bin)->id, bodyOutId = M.graph.node(bout)->id;
        std::map<int, int> real;  // placeholder -> node index
        auto place = [&](std::unique_ptr<FlowNode> n, int tag, int bodyId) {
            if (n->inputs.empty() && n->outputs.empty()) return;
            n->position = ipos;
            const int idx = addNode(std::move(n));
            real[tag] = idx;
            std::vector<int> o = origin[instId];
            o.push_back(bodyId);
            origin[nodes_[idx]->id] = std::move(o);
        };
        place(std::move(ei), EI, bodyInId);
        place(std::move(di), DI, bodyInId);
        place(std::move(eo), EO, bodyOutId);
        place(std::move(dO), DO, bodyOutId);

        // 3. Re-point wires at the tunnels (component indices unchanged).
        int dropped = 0;
        for (auto& w : wires_) {
            auto retarget = [&](std::map<int, Slot>& m, int pin, int& node, int& pinOut) {
                auto it = m.find(pin);
                if (it == m.end()) { ++dropped; return; }
                node = real[it->second.node];
                pinOut = it->second.pin;
            };
            if (w.targetNode == i) retarget(instIn, w.targetPin, w.targetNode, w.targetPin);
            if (w.sourceNode == tin) retarget(tinOut, w.sourcePin, w.sourceNode, w.sourcePin);
            if (w.targetNode == tout) retarget(toutIn, w.targetPin, w.targetNode, w.targetPin);
            if (w.sourceNode == i) retarget(instOut, w.sourcePin, w.sourceNode, w.sourcePin);
        }
        if (dropped > 0)
            rep.messages.push_back("macro '" + rm.name + "': " + std::to_string(dropped) +
                                   " wire(s) on orphaned pins were not expanded");
        ++revision_;

        // 4. Remove the instance and the body tunnels.
        std::vector<int> gone{i, tin, tout};
        std::sort(gone.rbegin(), gone.rend());
        for (int g : gone) removeNode(g);
        ++rep.instancesExpanded;
    }
    rep.origin.reserve(nodes_.size());
    for (const auto& n : nodes_) {
        auto it = origin.find(n->id);
        rep.origin.push_back(it == origin.end() ? std::vector<int>{n->id} : it->second);
    }
    rep.ok = rep.errors.empty();
    return rep;
}

inline std::unique_ptr<FlowGraph> FlowGraph::compile(MacroExpansion* report) const {
    auto g = std::make_unique<FlowGraph>();
    g->fromJson(toJson());
    // Same library objects (the document form only carries names).
    g->libraries_ = libraries_;
    g->missingLibraries_ = missingLibraries_;
    g->librarySeen_ = librarySeen_;
    g->functionRedirects_ = functionRedirects_;
    g->macroRedirects_ = macroRedirects_;
    MacroExpansion r = g->expandMacrosWith(*this);
    if (report) *report = std::move(r);
    return g;
}

namespace flow_macro_detail {
inline void compileKeyRec(const FlowGraph& g, unsigned long long& k, std::set<const FlowGraph*>& seen) {
    if (!seen.insert(&g).second) return;
    auto mix = [&k](unsigned long long v) { k = k * 1099511628211ull ^ (v + 0x9e3779b97f4a7c15ull); };
    mix(g.revision());
    for (const auto& f : g.functions()) mix(f->graph.revision());
    for (const auto& m : g.macros()) mix(m->graph.revision());
    for (const auto& l : g.libraries()) if (l) compileKeyRec(l->graph(), k, seen);
}
} // namespace flow_macro_detail

inline unsigned long long FlowGraph::compileKey() const {
    unsigned long long k = 1469598103934665603ull;
    std::set<const FlowGraph*> seen;
    flow_macro_detail::compileKeyRec(*this, k, seen);
    return k;
}

// ============================================================================
// Serialization (format 4)
// ============================================================================
inline bool FlowGraph::usesV4Features() const {
    if (!macros_.empty() || !libraries_.empty() || !missingLibraries_.empty()) return true;
    if (!functionRedirects_.empty() || !macroRedirects_.empty()) return true;
    for (const auto& n : nodes_) {
        if (flow_macro_detail::isMacroNodeType(n->type) || flow_macro_detail::isTunnelType(n->type)) return true;
        if (!flow_fn_detail::libraryOf(*n).empty()) return true;
    }
    for (const auto& f : functions_) if (f->graph.usesV4Features()) return true;
    return false;
}

inline JsonValue FlowGraph::macrosJson() const {
    using namespace flow_json_detail;
    std::vector<JsonValue> arr;
    auto pins = [](const std::vector<FlowPin>& ps) {
        std::vector<JsonValue> a;
        for (const auto& p : ps) a.push_back(pinToJson(p, true));
        return JsonValue::makeArray(std::move(a));
    };
    for (const auto& m : macros_) {
        std::vector<FlowPin> locals;
        for (const auto& l : m->locals) locals.push_back(l.value);
        std::vector<std::pair<std::string, JsonValue>> kv = {
            {"name", JsonValue::makeString(m->name)},
            {"inputs", pins(m->inputs)},
            {"outputs", pins(m->outputs)},
        };
        if (m->isPrivate) kv.emplace_back("private", JsonValue::makeBool(true));
        if (!m->description.empty()) kv.emplace_back("description", JsonValue::makeString(m->description));
        if (!m->category.empty()) kv.emplace_back("category", JsonValue::makeString(m->category));
        if (!locals.empty()) kv.emplace_back("locals", pins(locals));
        kv.emplace_back("graph", m->graph.toJson());
        arr.push_back(JsonValue::makeObject(std::move(kv)));
    }
    return JsonValue::makeArray(std::move(arr));
}

inline void FlowGraph::loadMacrosJson(const JsonValue& j) {
    using namespace flow_json_detail;
    if (j.type() != JsonValue::Type::Array) return;
    for (const auto& mj : j.asArray()) {
        if (mj.type() != JsonValue::Type::Object) continue;
        const JsonValue* nm = mj.find("name");
        if (!nm || !flow_fn_detail::validFunctionName(nm->asString()) || findMacro(nm->asString())) continue;
        auto m = std::make_shared<FlowMacro>();
        m->name = nm->asString();
        if (const JsonValue* v = mj.find("private")) m->isPrivate = v->asBool();
        if (const JsonValue* v = mj.find("description")) m->description = v->asString();
        if (const JsonValue* v = mj.find("category")) m->category = v->asString();
        auto readPins = [&](const char* key, std::vector<FlowPin>& out) {
            const JsonValue* a = mj.find(key);
            if (!a || a->type() != JsonValue::Type::Array) return;
            for (const auto& pj : a->asArray())
                if (pj.type() == JsonValue::Type::Object) out.push_back(flow_fn_detail::cleanPin(pinFromJson(pj)));
        };
        readPins("inputs", m->inputs);
        readPins("outputs", m->outputs);
        // Untrusted documents: drop invalid signatures instead of building
        // a macro the runtime cannot expand consistently.
        if (!flow_macro_detail::validMacroSignature(m->inputs, nullptr) ||
            !flow_macro_detail::validMacroSignature(m->outputs, nullptr))
            continue;
        std::vector<FlowPin> locals;
        readPins("locals", locals);
        for (const auto& l : locals) if (!l.name.empty()) m->declareLocal(l.name, l);
        if (const JsonValue* g = mj.find("graph")) m->graph.fromJson(*g);
        macros_.push_back(std::move(m));
    }
}

inline void FlowGraph::writeV4Json(std::vector<std::pair<std::string, JsonValue>>& kv) const {
    if (!macros_.empty()) kv.emplace_back("macros", macrosJson());
    std::vector<JsonValue> libs;
    for (const auto& l : libraries_) if (l) libs.push_back(JsonValue::makeString(l->name()));
    for (const auto& n : missingLibraries_) libs.push_back(JsonValue::makeString(n));
    if (!libs.empty()) kv.emplace_back("libraries", JsonValue::makeArray(std::move(libs)));
    auto redirects = [](const std::map<std::string, std::string>& m) {
        std::vector<std::pair<std::string, JsonValue>> o;
        for (const auto& e : m) o.emplace_back(e.first, JsonValue::makeString(e.second));
        return JsonValue::makeObject(std::move(o));
    };
    if (!functionRedirects_.empty() || !macroRedirects_.empty())
        kv.emplace_back("redirects", JsonValue::makeObject({{"functions", redirects(functionRedirects_)},
                                                            {"macros", redirects(macroRedirects_)}}));
}

inline void FlowGraph::readV4Json(const JsonValue& root) {
    if (const JsonValue* m = root.find("macros")) loadMacrosJson(*m);
    if (const JsonValue* libs = root.find("libraries")) {
        if (libs->type() == JsonValue::Type::Array) {
            for (const auto& lj : libs->asArray()) {
                const std::string name = lj.asString();
                if (name.empty() || findLibrary(name) ||
                    std::find(missingLibraries_.begin(), missingLibraries_.end(), name) != missingLibraries_.end())
                    continue;
                auto lib = FlowLibraryRegistry::find(name);
                if (!lib || !addLibrary(lib)) missingLibraries_.push_back(name);
            }
        }
    }
    if (const JsonValue* r = root.find("redirects")) {
        auto read = [](const JsonValue* o, std::map<std::string, std::string>& m) {
            if (!o || o->type() != JsonValue::Type::Object) return;
            for (const auto& e : o->asObject()) m[e.first] = e.second.asString();
        };
        read(r->find("functions"), functionRedirects_);
        read(r->find("macros"), macroRedirects_);
    }
}

} // namespace fm
