# FM Flow — gap matrix against open-source Blueprint-style node systems

This compares FM Flow (`engine/scripting/Flow.h`) with the open-source projects below. The repos were cloned and their graph model and runtime read line by line. Each row says what was ported and why.

| Project | License | Code read |
|---|---|---|
| [Orchestrator](https://github.com/CraterCrash/godot-orchestrator) (Godot 4 visual scripting) | Apache-2.0 | `src/orchestration/` (graph, node, node_pin, connection, variable, function, `nodes/*`) |
| [LiteGraph.js](https://github.com/jagenjo/litegraph.js) | MIT | `src/litegraph.js` (LGraph, LGraphNode: runStep, computeExecutionOrder, getAncestors, triggerSlot, isValidConnection, node modes, serialize/configure) |
| [Rete.js engine](https://github.com/retejs/engine) | MIT | all of `src/` (dataflow, control-flow, engines, cache, cancellable) |
| [node-blueprint](https://github.com/imengyu/node-blueprint) | MIT | `Base/Flow/*`, `Base/Debugger/EditorDebugRunner.ts` |
| [React Flow / xyflow](https://github.com/xyflow/xyflow) | MIT | `packages/system/src/utils/graph.ts`, `edges/general.ts` (it is a UI library, so only the graph utilities apply) |
| [godot-visual-script](https://github.com/godotengine/godot-visual-script) | MIT | `visual_script.cpp` `_call_internal` / `_dependency_step` (flow-stack executor, ported in the previous FM Flow commit) |

Tests: `tests/flow_blueprint_test.cpp` (this matrix) and `tests/flow_exec_test.cpp` (exec pins).

## Implemented

| # | Gap in FM Flow | Reference | FM Flow API |
|---|---|---|---|
| 1 | Nodes were only addressable by index, which shifts on delete | LiteGraph `node.id` / `last_node_id`; Orchestrator `OScriptNode::get_id`; node-blueprint `uid` | `FlowNode::id`, `FlowGraph::indexOfId`, `findNodeById`; ids are serialized and never reused |
| 2 | No node position/size; no bounds or marquee queries | LiteGraph `pos/size`; Orchestrator `set_position/set_size`; xyflow `getNodesBounds`, `getNodesInside` | `position`, `size`, `nodesBounds()`, `nodesInside(min,max,partial)` |
| 3 | No way to mute or bypass a node | LiteGraph `mode` (ALWAYS/NEVER) + bypass | `FlowNode::Mode::{Always,Disabled,Bypass}`, honoured by `execute`, `runFrom` and pure-node pulls; `applyBypass()` |
| 4 | No debugger | node-blueprint `EditorDebugRunner` (breakpoints, global disable, nodeStack, temps, step/next/resume); Orchestrator `BreakpointFlags` | `FlowNode::breakpoint`, `setBreakpointsEnabled`, `isPaused`, `pausedNode`, `pausedFlowStack`, `pausedPinValues`, `resume`, `stepNext`; a pause is cancelled if the graph structure changes |
| 5 | No wildcard pin | LiteGraph `"*"`; Orchestrator Variant pins; node-blueprint `NodeParamType.Any` | `PinType::Any` + `FlowPin::valueType` / `effectiveType()`; Any never connects to Exec |
| 6 | Nodes could not veto or observe connections | LiteGraph `onConnectInput/onConnectOutput`; Orchestrator `on_pin_connected/on_pin_disconnected` | `canConnectInput/Output`, `onPinConnected/Disconnected` |
| 7 | An exec node could not tell which exec input fired it | Rete `ControlFlow.execute(input, forward)` | `FlowContext::execInput` (ordinal among Exec inputs) |
| 8 | No loop break, no for-each | Orchestrator `for_loop` / `for_each` (`break` input, `aborted` output) | `ForLoop` gains `break` and `aborted` (pins appended, so old indices are unchanged); `ForEach` over `ctx.arrays` |
| 9 | No latent nodes | Orchestrator `delay` / `await`; VisualScript `STEP_YIELD_BIT`; Rete cancellable | `kStepYield`, `kResumeYield`, `FlowExecutor::tick(dt)`, `pendingLatentCount`, `cancelPending`; `ExecDelay` follows Blueprint semantics (the rest of the event continues; retrigger while pending is ignored) |
| 10 | Missing control/utility nodes | Orchestrator `switch`, `select`, `chance`, `random`, `reroute`, `comment`, `compose/decompose` | `SwitchInt`, `SwitchString` (cases in params, `addCase`), `Select`, `Chance`, `RandomExec` (seedable `ctx.rng`), `Reroute`, `ExecReroute`, `Comment`, `MakeVec2/3`, `BreakVec2/3` |
| 11 | No custom events | Orchestrator `emit_signal`; LiteGraph `trigger` | `EmitEvent` → `Event` nodes (new `payload` output), run synchronously; `setMaxEventDepth` recursion guard |
| 12 | Pins could not be added or removed without corrupting wires | Orchestrator `editable_pin_node`; LiteGraph `addInput/removeInput` | `insertInputPin/insertOutputPin/removeInputPin/removeOutputPin`, which re-index wires |
| 13 | No copy/paste/duplicate | Orchestrator `export_nodes` / `import_nodes` (id remap), `duplicate_node` | `exportNodes`, `importNodes(json, offset)`, `duplicateNodes`; only wires inside the selection are copied |
| 14 | No graph queries | xyflow `getIncomers/getOutgoers/getConnectedEdges`; LiteGraph `getAncestors`, `findNodesByType`, `findNodeByTitle`, `isInputConnected` | `incomers`, `outgoers`, `ancestors`, `connectedWires`, `isInputConnected`, `isOutputConnected`, `findNodesByType`, `findNodeByLabel` |
| 15 | No typed graph variables; Blackboard lacked vec2/vec4 | Orchestrator `OScriptVariable`; node-blueprint `NodeVariable` | `declareVariable/removeVariable/findVariable/applyVariableDefaults`, typed `GetVar`/`SetVar`, Blackboard `vec2s/vec4s`, `setFromPin`, `has` |
| 16 | The format version was written but ignored on load | Orchestrator `_upgrade`; LiteGraph `configure` | Writes v2 (id, pos, size, mode, breakpoint, Any `valueType`, variables); loads v1/v2; refuses newer versions and leaves the graph intact |
| 17 | Legacy executor: O(N·W) wire scans; Gate only skipped its direct child; Gate's only output (type None) could not be wired, so gating never fired | LiteGraph per-slot link lists | Incoming-wire lists; gating is transitive; Gate gains `value → out` (Any) pass-through pins |
| 18 | No change tracking or profiling | LiteGraph `connectionChange`, `onNodeTrace`, `execution_time` | `FlowGraph::revision()`, `setTraceCallback`, `nodeExecutionCounts`, `resetProfile` |

## Considered and not ported

| Item | Reason |
|---|---|
| Rete dataflow cache with downstream `reset(nodeId)` | FM pure nodes read live context (blackboard, arrays, delta). Caching across steps would return stale values. FM Flow re-evaluates pure nodes once per exec step, which is what VisualScript does with `_dependency_step`. |
| Rete fan-out of one exec output to many targets | Blueprint/Orchestrator semantics are one target per exec output; use `ExecSequence` instead. |
| Rete/LiteGraph multiple feeders on one data input | Blueprint semantics are one feeder; rewiring replaces it. |
| LiteGraph deferred actions, ON_TRIGGER mode | Covered by exec pins and latent nodes. |
| React Flow rendering, panning and zooming | UI library; the FM editor is native. Only its graph utilities (rows 2 and 14) apply. |

## Still open

- **Exec function graphs** (Orchestrator `function_entry` / `function_result` / `call_function`; node-blueprint function graphs). FM has data-only subgraphs (`FlowGroups.h`). Exec functions with inputs and return values are the next step.
- **Split / recombine struct pins** (Orchestrator `split_pin`). `MakeVec*`/`BreakVec*` nodes cover this for now.
- **Node reconstruction on type upgrade** (Orchestrator `reconstruct_node`, orphaned pins). Unknown node types already load as placeholders that keep their pins and wires.
