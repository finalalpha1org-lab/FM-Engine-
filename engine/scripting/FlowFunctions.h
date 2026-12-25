// ============================================================================
// FM Engine — FM Flow: function graphs
// ----------------------------------------------------------------------------
// Reusable functions inside a graph, called again and again from the graph
// or from other functions (including themselves). Modelled on Orchestrator's
// OScriptFunction + OScriptNodeFunctionEntry / OScriptNodeFunctionResult /
// OScriptNodeCallScriptFunction (Apache-2.0), with Unreal Blueprint function
// rules where Orchestrator delegates to GDScript:
//
//   FlowFunction   name, parameters, return values, local variables, pure
//                  flag and a body FlowGraph. Owned by the root FlowGraph
//                  (FlowGraph::addFunction) and saved with it (format 3).
//   FunctionEntry  body start. Outputs: "then" (exec) + one data output per
//                  parameter (Orchestrator create_pins_for_function_entry).
//   FunctionResult body return. Inputs: "exec" + one data input per return
//                  value. Reaching it ends the call (several are allowed,
//                  like Unreal's multiple Return nodes); a body that ends
//                  without one returns the declared defaults.
//   CallFunction   caller. Inputs: "exec" + parameters, outputs: "then" +
//                  return values. A PURE function's call node has no exec
//                  pins and is evaluated on demand like any data node.
//
// Runtime: each call runs the body on a per-depth copy of the body graph
// (frame) with a nested FlowExecutor on the caller's FlowContext, so
// recursion gets its own pin values and node state at every depth, events
// emitted inside a function reach the outer graph, and graph variables are
// shared. Local variables are scoped to the call (saved/restored around it).
// Calls deeper than FlowContext::maxCallDepth fail with an error instead of
// overflowing the stack. Latent nodes (Delay) are refused inside functions,
// as in Unreal: a function call always runs to completion.
//
// Editing: changing a signature (setFunctionSignature / setFunctionPure)
// reconstructs the Entry/Result nodes and every call node with
// FlowGraph::reconstructNode, so wires survive by pin name and the ones that
// no longer fit become orphaned pins instead of disappearing.
//
// This header is included at the end of Flow.h; include Flow.h.
// ============================================================================
#pragma once

#include "scripting/Flow.h"

namespace fm {

// ============================================================================
// FlowFunction
// ============================================================================
struct FlowFunction {
    std::string name;
    std::string description;
    bool pure = false;                 // call node without exec pins
    bool isPrivate = false;            // library functions: callable only inside the library
    std::vector<FlowPin> params;       // name, type, default value
    std::vector<FlowPin> returns;      // name, type, default (returned if no Result runs)
    std::vector<FlowVariable> locals;  // per-call blackboard entries
    FlowGraph graph;                   // body: one FunctionEntry, any FunctionResults

    // Runtime statistics (not saved).
    long callCount = 0;

    int entryNode() const { return findEntry(graph); }
    std::vector<int> resultNodes() const { return graph.findNodesByType("FunctionResult"); }
    const FlowPin* findParam(const std::string& n) const {
        for (const auto& p : params) if (p.name == n) return &p;
        return nullptr;
    }
    const FlowPin* findReturn(const std::string& n) const {
        for (const auto& p : returns) if (p.name == n) return &p;
        return nullptr;
    }
    // Declares (or redeclares) a local variable.
    void declareLocal(const std::string& n, const FlowPin& def) {
        FlowVariable v{def, ""};
        v.value.name = n;
        for (auto& l : locals) if (l.value.name == n) { l = v; return; }
        locals.push_back(v);
    }

    static int findEntry(const FlowGraph& g) {
        const auto e = g.findNodesByType("FunctionEntry");
        return e.empty() ? -1 : e.front();
    }

    // Per-depth copies of `graph` used by calls (frames[d] runs calls at
    // nesting depth d). Rebuilt when the body changes.
    std::vector<std::unique_ptr<FlowGraph>> frames;
    // frameMaps[d][bodyIndex] = node index in frames[d] (-1 for macro
    // instances, which the frame holds in expanded form).
    std::vector<std::vector<int>> frameMaps;
    unsigned long long framesRevision = ~0ull;
};

namespace flow_fn_detail {
inline std::string functionOf(const FlowNode& n) {
    if (const JsonValue* f = n.params.find("function")) return f->asString();
    return "";
}
// Library a call node / macro instance is bound to ("" = resolve by scope).
inline std::string libraryOf(const FlowNode& n) {
    if (n.params.type() != JsonValue::Type::Object) return "";
    if (const JsonValue* f = n.params.find("library")) return f->asString();
    return "";
}
inline JsonValue functionParams(const std::string& name, const std::string& library = "") {
    if (library.empty()) return JsonValue::makeObject({{"function", JsonValue::makeString(name)}});
    return JsonValue::makeObject({{"function", JsonValue::makeString(name)}, {"library", JsonValue::makeString(library)}});
}
inline bool isFunctionNodeType(const std::string& t) {
    return t == "CallFunction" || t == "FunctionEntry" || t == "FunctionResult";
}
inline FlowPin cleanPin(const FlowPin& p) {
    FlowPin q = p;
    q.split = false;
    q.orphaned = false;
    q.valueType = PinType::None;
    return q;
}
inline FlowPin execPin(const char* n) {
    FlowPin p;
    p.name = n;
    p.type = PinType::Exec;
    return p;
}
// Copies a pin's value by NAME into the matching pin of `dst`.
inline FlowPin* findLive(std::vector<FlowPin>& pins, const std::string& n) {
    for (auto& p : pins) if (!p.orphaned && p.type != PinType::Exec && p.name == n) return &p;
    return nullptr;
}
inline const FlowPin* findLive(const std::vector<FlowPin>& pins, const std::string& n) {
    for (const auto& p : pins) if (!p.orphaned && p.type != PinType::Exec && p.name == n) return &p;
    return nullptr;
}

// Saves and restores the blackboard entries of a function's locals so each
// call (and each recursion level) gets fresh locals.
class LocalScope {
public:
    LocalScope(FlowBlackboard& bb, const std::vector<FlowVariable>& locals) : bb_(bb) {
        for (const auto& l : locals) {
            Saved s;
            s.key = l.value.name;
            save(bb.floats, s.key, s.f);
            save(bb.ints, s.key, s.i);
            save(bb.bools, s.key, s.b);
            save(bb.strings, s.key, s.s);
            save(bb.vec2s, s.key, s.v2);
            save(bb.vec3s, s.key, s.v3);
            save(bb.vec4s, s.key, s.v4);
            saved_.push_back(std::move(s));
            bb.setFromPin(l.value.name, l.value);
        }
    }
    ~LocalScope() {
        for (const auto& s : saved_) {
            restore(bb_.floats, s.key, s.f);
            restore(bb_.ints, s.key, s.i);
            restore(bb_.bools, s.key, s.b);
            restore(bb_.strings, s.key, s.s);
            restore(bb_.vec2s, s.key, s.v2);
            restore(bb_.vec3s, s.key, s.v3);
            restore(bb_.vec4s, s.key, s.v4);
        }
    }
    LocalScope(const LocalScope&) = delete;
    LocalScope& operator=(const LocalScope&) = delete;

private:
    template <typename T>
    struct Opt { bool has = false; T v{}; };
    struct Saved {
        std::string key;
        Opt<float> f; Opt<int> i; Opt<bool> b; Opt<std::string> s;
        Opt<Vec2> v2; Opt<Vec3> v3; Opt<Vec4> v4;
    };
    template <typename M, typename T>
    static void save(M& m, const std::string& k, Opt<T>& o) {
        auto it = m.find(k);
        if (it != m.end()) { o.has = true; o.v = it->second; }
    }
    template <typename M, typename T>
    static void restore(M& m, const std::string& k, const Opt<T>& o) {
        if (o.has) m[k] = o.v;
        else m.erase(k);
    }
    FlowBlackboard& bb_;
    std::vector<Saved> saved_;
};
} // namespace flow_fn_detail

inline const std::string& flowLibraryName(const FlowLibrary& l);  // FlowMacros.h

// Runs function `name` of ctx.functionLibrary: reads the arguments from
// `caller`'s data inputs (by parameter name; missing ones use the declared
// default) and writes the return values into `caller`'s data outputs (by
// name). Returns false with ctx.error set on failure.
inline bool flowCallFunction(FlowContext& ctx, const std::string& name, FlowNode& caller);

// ============================================================================
// Nodes
// ============================================================================
class FunctionEntryNode : public FlowNode {
public:
    explicit FunctionEntryNode(const std::string& fn = "") {
        type = "FunctionEntry";
        label = fn.empty() ? "Function Entry" : fn;
        params = flow_fn_detail::functionParams(fn);
        outputs.push_back(flow_fn_detail::execPin("then"));
    }
    std::string functionName() const { return flow_fn_detail::functionOf(*this); }
    void execute(FlowContext&) override {}  // outputs are set by the caller
    bool allocatePins(const FlowGraph& library, std::vector<FlowPin>& ins,
                      std::vector<FlowPin>& outs) const override {
        const FlowFunction* fn = library.findFunction(functionName());
        if (!fn) return false;
        ins.clear();
        outs.clear();
        outs.push_back(flow_fn_detail::execPin("then"));
        for (const auto& p : fn->params) outs.push_back(flow_fn_detail::cleanPin(p));
        return true;
    }
};

class FunctionResultNode : public FlowNode {
public:
    explicit FunctionResultNode(const std::string& fn = "") {
        type = "FunctionResult";
        label = "Return";
        params = flow_fn_detail::functionParams(fn);
        inputs.push_back(flow_fn_detail::execPin("exec"));
    }
    std::string functionName() const { return flow_fn_detail::functionOf(*this); }
    void execute(FlowContext& ctx) override { publish(ctx); }
    // Reaching a Result returns from the function: the whole body run ends
    // (VisualScript STEP_EXIT_FUNCTION_BIT).
    int step(FlowContext& ctx, StartMode) override {
        publish(ctx);
        return kNoOutput | kStepExit;
    }
    bool allocatePins(const FlowGraph& library, std::vector<FlowPin>& ins,
                      std::vector<FlowPin>& outs) const override {
        const FlowFunction* fn = library.findFunction(functionName());
        if (!fn) return false;
        ins.clear();
        outs.clear();
        ins.push_back(flow_fn_detail::execPin("exec"));
        for (const auto& p : fn->returns) ins.push_back(flow_fn_detail::cleanPin(p));
        return true;
    }

private:
    void publish(FlowContext& ctx) {
        if (!ctx.functionReturn) return;
        for (auto& r : *ctx.functionReturn)
            if (const FlowPin* in = flow_fn_detail::findLive(inputs, r.name)) copyPinValue(*in, r);
        ctx.functionReturned = true;
    }
};

class CallFunctionNode : public FlowNode {
public:
    explicit CallFunctionNode(const std::string& fn = "") {
        type = "CallFunction";
        label = fn.empty() ? "Call Function" : fn;
        params = flow_fn_detail::functionParams(fn);
        inputs.push_back(flow_fn_detail::execPin("exec"));
        outputs.push_back(flow_fn_detail::execPin("then"));
    }
    std::string functionName() const { return flow_fn_detail::functionOf(*this); }
    std::string libraryName() const { return flow_fn_detail::libraryOf(*this); }
    void execute(FlowContext& ctx) override { flowCallFunction(ctx, functionName(), *this); }
    int step(FlowContext& ctx, StartMode) override {
        flowCallFunction(ctx, functionName(), *this);
        return 0;
    }
    bool allocatePins(const FlowGraph& library, std::vector<FlowPin>& ins,
                      std::vector<FlowPin>& outs) const override {
        const FlowFunction* fn = library.resolveFunction(functionName(), libraryName()).fn.get();
        if (!fn) return false;
        ins.clear();
        outs.clear();
        if (!fn->pure) {
            ins.push_back(flow_fn_detail::execPin("exec"));
            outs.push_back(flow_fn_detail::execPin("then"));
        }
        for (const auto& p : fn->params) ins.push_back(flow_fn_detail::cleanPin(p));
        for (const auto& p : fn->returns) outs.push_back(flow_fn_detail::cleanPin(p));
        return true;
    }
};

inline std::unique_ptr<FlowNode> createFlowMacroNode(const std::string& type);  // FlowMacros.h
inline std::unique_ptr<FlowNode> createFlowFunctionNode(const std::string& type) {
    if (type == "CallFunction")   return std::make_unique<CallFunctionNode>();
    if (type == "FunctionEntry")  return std::make_unique<FunctionEntryNode>();
    if (type == "FunctionResult") return std::make_unique<FunctionResultNode>();
    return createFlowMacroNode(type);
}

// ============================================================================
// Call runtime
// ============================================================================
namespace flow_fn_detail {
inline bool callFunctionImpl(FlowContext& ctx, const std::string& name, FlowNode& caller, bool rebuilt);
}
inline bool flowCallFunction(FlowContext& ctx, const std::string& name, FlowNode& caller) {
    return flow_fn_detail::callFunctionImpl(ctx, name, caller, false);
}
inline bool flow_fn_detail::callFunctionImpl(FlowContext& ctx, const std::string& name, FlowNode& caller,
                                             bool rebuilt) {
    using namespace flow_fn_detail;
    FlowGraph* lib = ctx.functionLibrary;
    if (!lib) { ctx.error = "function '" + name + "' called outside a graph run"; return false; }
    // Hold a reference: the body may remove the function while it runs.
    // Resolution follows the caller's scope: this graph, then attached
    // libraries; a library function's body runs in the library's scope.
    FlowGraph::ResolvedFunction resolved = lib->resolveFunction(name, libraryOf(caller));
    std::shared_ptr<FlowFunction> keep = resolved.fn;
    if (!keep) {
        const std::string l = libraryOf(caller);
        ctx.error = "unknown function '" + name + "'" + (l.empty() ? std::string() : " in library '" + l + "'");
        return false;
    }
    FlowFunction& fn = *keep;
    FlowGraph* owner = resolved.owner ? resolved.owner : lib;
    if (ctx.callDepth >= ctx.maxCallDepth) {
        ctx.error = "function call depth limit (" + std::to_string(ctx.maxCallDepth) + ") exceeded in '" + name +
                    "' - runaway recursion?";
        return false;
    }

    // Frame for this depth (a private copy of the body graph, with macro
    // instances expanded in the owner's scope).
    const bool usesMacros = fn.graph.hasMacroInstances();
    const unsigned long long key =
        usesMacros ? owner->compileKey() * 1000003ull + fn.graph.revision() : fn.graph.revision();
    if (fn.framesRevision != key) {
        fn.frames.clear();
        fn.frameMaps.clear();
        fn.framesRevision = key;
    }
    const std::size_t depth = static_cast<std::size_t>(ctx.callDepth);
    if (fn.frames.size() <= depth) {
        fn.frames.resize(depth + 1);
        fn.frameMaps.resize(depth + 1);
    }
    if (!fn.frames[depth]) {
        auto g = std::make_unique<FlowGraph>();
        if (!g->fromJson(fn.graph.toJson())) { ctx.error = "function '" + name + "': body failed to load"; return false; }
        if (usesMacros) {
            FlowGraph::MacroExpansion ex = g->expandMacrosWith(*owner);
            if (!ex.ok) {
                ctx.error = "function '" + name + "': " + (ex.errors.empty() ? std::string("macro expansion failed") : ex.errors.front());
                return false;
            }
        }
        std::vector<int> map(static_cast<std::size_t>(fn.graph.nodeCount()), -1);
        for (int b = 0; b < fn.graph.nodeCount(); ++b)
            if (fn.graph.node(b)->type != "MacroInstance") map[b] = g->indexOfId(fn.graph.node(b)->id);
        fn.frameMaps[depth] = std::move(map);
        fn.frames[depth] = std::move(g);
    }
    FlowGraph& frame = *fn.frames[depth];
    // Defaults edited in place (pin values, node params, modes) do not bump
    // the body's revision: copy them from the definition on every call.
    // Nodes are matched by id (macro expansion adds nodes); pin counts are
    // compared so a layout change made behind the graph's back rebuilds the
    // frame instead of mis-syncing.
    const std::vector<int>& fmap = fn.frameMaps[depth];
    bool layoutOk = static_cast<int>(fmap.size()) == fn.graph.nodeCount();
    for (int i = 0; layoutOk && i < fn.graph.nodeCount(); ++i) {
        const FlowNode* d = fn.graph.node(i);
        if (d->type == "MacroInstance") continue;
        FlowNode* f = frame.node(fmap[i]);
        layoutOk = f && d->inputs.size() == f->inputs.size() && d->outputs.size() == f->outputs.size() &&
                   d->type == f->type;
        if (!layoutOk) break;
        f->inputs = d->inputs;
        f->params = d->params;
        f->mode = d->mode;
    }
    if (!layoutOk) {
        fn.frames.clear();
        fn.frameMaps.clear();
        fn.framesRevision = ~0ull;
        if (rebuilt) { ctx.error = "function '" + name + "': body copy does not match its definition"; return false; }
        return callFunctionImpl(ctx, name, caller, true);
    }
    const int entry = FlowFunction::findEntry(frame);
    if (entry < 0) { ctx.error = "function '" + name + "' has no FunctionEntry node"; return false; }

    // Arguments: caller inputs by parameter name, else declared defaults.
    std::vector<FlowPin> args;
    for (const auto& p : fn.params) {
        FlowPin a = cleanPin(p);
        if (const FlowPin* in = findLive(caller.inputs, p.name)) copyPinValue(*in, a);
        args.push_back(a);
    }
    FlowExecutor ex;
    ex.setNested(true);
    ex.setBreakpointsEnabled(false);
    ex.reset(frame);  // fresh node state (loop counters, DoOnce...) per call
    FlowNode* en = frame.node(entry);
    for (auto& o : en->outputs)
        if (o.type != PinType::Exec && !o.orphaned)
            for (const auto& a : args) if (a.name == o.name) { copyPinValue(a, o); break; }

    std::vector<FlowPin> results;
    for (const auto& r : fn.returns) results.push_back(cleanPin(r));

    // Run the body on the caller's context.
    std::vector<FlowPin>* savedReturn = ctx.functionReturn;
    const bool savedReturned = ctx.functionReturned;
    const int savedInput = ctx.execInput;
    const float savedYield = ctx.yieldSeconds;
    FlowGraph* savedLibrary = ctx.functionLibrary;
    bool ok;
    {
        LocalScope locals(ctx.blackboard, fn.locals);
        ctx.functionReturn = &results;
        ctx.functionReturned = false;
        ctx.functionLibrary = owner;  // library bodies resolve in their own scope
        ++ctx.callDepth;
        ok = ex.runFrom(frame, ctx, entry);
        --ctx.callDepth;
    }
    ctx.functionLibrary = savedLibrary;
    ctx.functionReturn = savedReturn;
    ctx.functionReturned = savedReturned;
    ctx.execInput = savedInput;
    ctx.yieldSeconds = savedYield;
    ++fn.callCount;

    if (ok && ex.pendingLatentCount() > 0) {
        ex.cancelPending();
        ctx.error = "function '" + name + "' contains a latent action (Delay); functions must run to completion";
        return false;
    }
    if (!ok) {
        const std::string why = ex.lastError().empty() ? ctx.error : ex.lastError();
        ctx.error = "in function '" + name + "': " + why;
        return false;
    }
    for (auto& o : caller.outputs)
        if (o.type != PinType::Exec && !o.orphaned)
            if (const FlowPin* r = findLive(results, o.name)) copyPinValue(*r, o);
    return true;
}

// ============================================================================
// FlowGraph function API
// ============================================================================
namespace flow_fn_detail {
inline bool validSignature(const std::vector<FlowPin>& pins, std::string* why) {
    std::vector<std::string> seen;
    for (const auto& p : pins) {
        if (p.name.empty()) { if (why) *why = "empty pin name"; return false; }
        if (p.name == "exec" || p.name == "then") { if (why) *why = "'" + p.name + "' is reserved"; return false; }
        if (p.type == PinType::Exec || p.type == PinType::None) {
            if (why) *why = "pin '" + p.name + "' must be a data type";
            return false;
        }
        if (std::find(seen.begin(), seen.end(), p.name) != seen.end()) {
            if (why) *why = "duplicate pin '" + p.name + "'";
            return false;
        }
        seen.push_back(p.name);
    }
    return true;
}
inline bool validFunctionName(const std::string& n) {
    if (n.empty()) return false;
    for (char c : n) if (c == '"' || c == '\\' || static_cast<unsigned char>(c) < 32) return false;
    return true;
}
// Every graph that can hold call nodes: the root, all function bodies and
// all macro bodies (defined in FlowMacros.h, FlowMacro is incomplete here).
inline std::vector<FlowGraph*> allGraphs(FlowGraph& root);
inline std::vector<const FlowGraph*> allGraphs(const FlowGraph& root);
// Same, with a human-readable location ("graph", "function 'f'", "macro 'm'").
inline std::vector<std::pair<const FlowGraph*, std::string>> namedGraphs(const FlowGraph& root);
inline void merge(FlowGraph::ReconstructReport& into, const FlowGraph::ReconstructReport& r) {
    into.kept += r.kept;
    into.orphaned += r.orphaned;
    into.dropped += r.dropped;
    into.healed += r.healed;
    into.splitRestored += r.splitRestored;
    into.ok = into.ok && r.ok;
    into.messages.insert(into.messages.end(), r.messages.begin(), r.messages.end());
}
} // namespace flow_fn_detail

inline FlowFunction* FlowGraph::findFunction(const std::string& name) {
    for (auto& f : functions_) if (f->name == name) return f.get();
    return nullptr;
}
inline const FlowFunction* FlowGraph::findFunction(const std::string& name) const {
    for (const auto& f : functions_) if (f->name == name) return f.get();
    return nullptr;
}
inline std::shared_ptr<FlowFunction> FlowGraph::functionPtr(const std::string& name) const {
    for (const auto& f : functions_) if (f->name == name) return f;
    return nullptr;
}
inline std::vector<std::string> FlowGraph::functionNames() const {
    std::vector<std::string> r;
    for (const auto& f : functions_) r.push_back(f->name);
    return r;
}

inline FlowFunction* FlowGraph::addFunction(const std::string& name, const std::vector<FlowPin>& params,
                                            const std::vector<FlowPin>& returns, bool pure) {
    using namespace flow_fn_detail;
    if (!validFunctionName(name) || findFunction(name)) return nullptr;
    if (!validSignature(params, nullptr) || !validSignature(returns, nullptr)) return nullptr;
    auto fn = std::make_shared<FlowFunction>();
    fn->name = name;
    fn->pure = pure;
    for (const auto& p : params) fn->params.push_back(cleanPin(p));
    for (const auto& p : returns) fn->returns.push_back(cleanPin(p));
    functions_.push_back(fn);
    ++revision_;

    // Body: Entry -> Result (Unreal pre-wires the two when there is a
    // return node; Orchestrator places both).
    auto entry = std::make_unique<FunctionEntryNode>(name);
    auto result = std::make_unique<FunctionResultNode>(name);
    std::vector<FlowPin> ins, outs;
    entry->allocatePins(*this, ins, outs);
    entry->inputs = ins;
    entry->outputs = outs;
    result->allocatePins(*this, ins, outs);
    result->inputs = ins;
    result->outputs = outs;
    result->position = Vec2{400, 0};
    const int e = fn->graph.addNode(std::move(entry));
    const int r = fn->graph.addNode(std::move(result));
    fn->graph.addWire(e, 0, r, 0);
    return fn.get();
}

inline int FlowGraph::addFunctionCall(const std::string& name, Vec2 position, const std::string& library) {
    return addFunctionCallIn(*this, name, position, library);
}

inline int FlowGraph::addFunctionCallIn(FlowGraph& body, const std::string& name, Vec2 position,
                                        const std::string& library) {
    const ResolvedFunction r = resolveFunction(name, library);
    if (!r.fn) return -1;
    if (r.fn->isPrivate && r.library && r.library != libraryOwner_) return -1;  // private to its library
    auto call = std::make_unique<CallFunctionNode>(r.name);
    // Calls into a library are bound to it (like Unreal call nodes bound to
    // their function library), so a local function added later with the
    // same name cannot silently take the call over.
    if (r.library) call->params = flow_fn_detail::functionParams(r.name, flowLibraryName(*r.library));
    std::vector<FlowPin> ins, outs;
    call->allocatePins(*this, ins, outs);
    call->inputs = ins;
    call->outputs = outs;
    call->position = position;
    return body.addNode(std::move(call));
}

inline int FlowGraph::functionCallCount(const std::string& name) const {
    int n = 0;
    for (const FlowGraph* g : flow_fn_detail::allGraphs(*this))
        for (int i : g->findNodesByType("CallFunction"))
            if (flow_fn_detail::functionOf(*g->node(i)) == name) ++n;
    return n;
}

inline bool FlowGraph::removeFunction(const std::string& name, bool removeCallNodes) {
    auto it = std::find_if(functions_.begin(), functions_.end(),
                           [&](const std::shared_ptr<FlowFunction>& f) { return f->name == name; });
    if (it == functions_.end()) return false;
    functions_.erase(it);
    ++revision_;
    if (!removeCallNodes) return true;
    for (FlowGraph* g : flow_fn_detail::allGraphs(*this)) {
        for (int i = g->nodeCount() - 1; i >= 0; --i) {
            const FlowNode* n = g->node(i);
            if (n->type == "CallFunction" && flow_fn_detail::functionOf(*n) == name) g->removeNode(i);
        }
    }
    return true;
}

inline bool FlowGraph::renameFunction(const std::string& from, const std::string& to) {
    FlowFunction* fn = findFunction(from);
    if (!fn || !flow_fn_detail::validFunctionName(to) || (from != to && findFunction(to))) return false;
    fn->name = to;
    // Library graphs leave a redirect so call nodes in other graphs follow
    // the rename (Unreal CoreRedirects ideology); see syncLibraries().
    if (libraryOwner_ && from != to) {
        for (auto& r : functionRedirects_) if (r.second == from) r.second = to;
        functionRedirects_.erase(to);
        functionRedirects_[from] = to;
    }
    for (FlowGraph* g : flow_fn_detail::allGraphs(*this)) {
        for (int i = 0; i < g->nodeCount(); ++i) {
            FlowNode* n = g->node(i);
            if (!flow_fn_detail::isFunctionNodeType(n->type) || flow_fn_detail::functionOf(*n) != from) continue;
            if (!flow_fn_detail::libraryOf(*n).empty()) continue;  // bound to another library
            n->params = flow_fn_detail::functionParams(to);
            if (n->label == from) n->label = to;
        }
        ++g->revision_;
    }
    ++revision_;
    return true;
}

inline FlowGraph::ReconstructReport FlowGraph::setFunctionSignature(const std::string& name,
                                                                    const std::vector<FlowPin>& params,
                                                                    const std::vector<FlowPin>& returns) {
    using namespace flow_fn_detail;
    ReconstructReport total;
    FlowFunction* fn = findFunction(name);
    std::string why;
    if (!fn) { total.messages.push_back("unknown function '" + name + "'"); return total; }
    if (!validSignature(params, &why) || !validSignature(returns, &why)) {
        total.messages.push_back("invalid signature: " + why);
        return total;
    }
    // Copy first: callers may pass fn->params / fn->returns themselves.
    std::vector<FlowPin> newParams, newReturns;
    for (const auto& p : params) newParams.push_back(cleanPin(p));
    for (const auto& p : returns) newReturns.push_back(cleanPin(p));
    fn->params = std::move(newParams);
    fn->returns = std::move(newReturns);
    ++revision_;
    total.ok = true;
    // Orchestrator: OScriptFunction "changed" -> every terminator and call
    // node reconstruct_node().
    for (FlowGraph* g : allGraphs(*this)) {
        for (int i = 0; i < g->nodeCount(); ++i) {
            const FlowNode* n = g->node(i);
            if (!isFunctionNodeType(n->type) || functionOf(*n) != name) continue;
            const bool terminator = n->type != "CallFunction";
            if (terminator && g != &fn->graph) continue;  // stray terminator elsewhere
            merge(total, g->reconstructNode(i, this));
        }
    }
    return total;
}

inline FlowGraph::ReconstructReport FlowGraph::setFunctionPure(const std::string& name, bool pure) {
    FlowFunction* fn = findFunction(name);
    if (!fn) {
        ReconstructReport r;
        r.messages.push_back("unknown function '" + name + "'");
        return r;
    }
    fn->pure = pure;
    return setFunctionSignature(name, fn->params, fn->returns);
}

inline std::vector<std::string> FlowGraph::validateFunctions() const {
    using namespace flow_fn_detail;
    std::vector<std::string> errors;
    for (const auto& f : functions_) {
        const FlowGraph& body = f->graph;
        const auto entries = body.findNodesByType("FunctionEntry");
        if (entries.empty()) errors.push_back("function '" + f->name + "': no FunctionEntry node");
        if (entries.size() > 1) errors.push_back("function '" + f->name + "': more than one FunctionEntry node");
        if (!f->returns.empty() && body.findNodesByType("FunctionResult").empty())
            errors.push_back("function '" + f->name + "': has return values but no FunctionResult node");
        for (int i = 0; i < body.nodeCount(); ++i) {
            const FlowNode* n = body.node(i);
            if (n->type == "ExecDelay" || n->type == "Delay")
                errors.push_back("function '" + f->name + "': latent node '" + n->label +
                                 "' is not allowed in a function");
            if ((n->type == "FunctionEntry" || n->type == "FunctionResult") && functionOf(*n) != f->name)
                errors.push_back("function '" + f->name + "': " + n->type + " belongs to '" + functionOf(*n) + "'");
        }
    }
    for (const auto& gw : namedGraphs(*this)) {
        const FlowGraph* g = gw.first;
        const std::string& where = gw.second;
        for (int i = 0; i < g->nodeCount(); ++i) {
            const FlowNode* n = g->node(i);
            if (n->type != "CallFunction") continue;
            const ResolvedFunction r = resolveFunction(functionOf(*n), libraryOf(*n));
            if (!r.fn) {
                const std::string l = libraryOf(*n);
                errors.push_back(where + ": call to unknown function '" + functionOf(*n) + "'" +
                                 (l.empty() ? std::string() : " in library '" + l + "'"));
            } else if (r.fn->isPrivate && r.library && r.library != libraryOwner_) {
                errors.push_back(where + ": function '" + r.name + "' is private to library '" +
                                 flowLibraryName(*r.library) + "'");
            }
        }
        for (const auto& o : g->orphanedPins()) {
            const FlowNode* n = g->node(o.node);
            const auto& pins = o.input ? n->inputs : n->outputs;
            errors.push_back(where + ": node '" + n->label + "' has orphaned pin '" + pins[o.pin].name + "'");
        }
    }
    return errors;
}

inline JsonValue FlowGraph::functionsJson() const {
    using namespace flow_json_detail;
    std::vector<JsonValue> arr;
    for (const auto& f : functions_) {
        auto pins = [](const std::vector<FlowPin>& ps) {
            std::vector<JsonValue> a;
            for (const auto& p : ps) a.push_back(pinToJson(p, true));
            return JsonValue::makeArray(std::move(a));
        };
        std::vector<FlowPin> locals;
        for (const auto& l : f->locals) locals.push_back(l.value);
        std::vector<std::pair<std::string, JsonValue>> kv = {
            {"name", JsonValue::makeString(f->name)},
            {"inputs", pins(f->params)},
            {"outputs", pins(f->returns)},
        };
        if (f->pure) kv.emplace_back("pure", JsonValue::makeBool(true));
        if (f->isPrivate) kv.emplace_back("private", JsonValue::makeBool(true));
        if (!f->description.empty()) kv.emplace_back("description", JsonValue::makeString(f->description));
        if (!locals.empty()) kv.emplace_back("locals", pins(locals));
        kv.emplace_back("graph", f->graph.toJson());
        arr.push_back(JsonValue::makeObject(std::move(kv)));
    }
    return JsonValue::makeArray(std::move(arr));
}

inline void FlowGraph::loadFunctionsJson(const JsonValue& j) {
    using namespace flow_json_detail;
    if (j.type() != JsonValue::Type::Array) return;
    for (const auto& fj : j.asArray()) {
        if (fj.type() != JsonValue::Type::Object) continue;
        const JsonValue* nm = fj.find("name");
        if (!nm || !flow_fn_detail::validFunctionName(nm->asString()) || findFunction(nm->asString())) continue;
        auto fn = std::make_shared<FlowFunction>();
        fn->name = nm->asString();
        if (const JsonValue* p = fj.find("pure")) fn->pure = p->asBool();
        if (const JsonValue* p = fj.find("private")) fn->isPrivate = p->asBool();
        if (const JsonValue* d = fj.find("description")) fn->description = d->asString();
        auto readPins = [&](const char* key, std::vector<FlowPin>& out) {
            const JsonValue* a = fj.find(key);
            if (!a || a->type() != JsonValue::Type::Array) return;
            for (const auto& pj : a->asArray())
                if (pj.type() == JsonValue::Type::Object) out.push_back(flow_fn_detail::cleanPin(pinFromJson(pj)));
        };
        readPins("inputs", fn->params);
        readPins("outputs", fn->returns);
        std::vector<FlowPin> locals;
        readPins("locals", locals);
        for (const auto& l : locals) if (!l.name.empty()) fn->declareLocal(l.name, l);
        if (const JsonValue* g = fj.find("graph")) fn->graph.fromJson(*g);
        functions_.push_back(std::move(fn));
    }
}

} // namespace fm
