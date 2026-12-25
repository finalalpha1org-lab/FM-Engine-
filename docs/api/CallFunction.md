# CallFunction

**Inherits:** [FlowNode](FlowNode.md)

Calls a function defined in this graph.

## Description

Runs the body of the function named by the node's `function` parameter (see `FlowGraph::addFunction`). Its data inputs are the function's parameters and its data outputs are the return values, both matched by name. Unwired parameters use the values on the node, missing ones use the function's declared defaults. The body runs to completion on the caller's context: graph variables are shared, local variables are per call, and an EmitEvent inside the body fires the outer graph's handlers. Recursion is allowed; every depth gets its own copy of the body, and calls deeper than `FlowContext::maxCallDepth` (64) fail with an error. A pure function's call node has no exec pins and is evaluated on demand like any data node. The pins are rebuilt automatically when the function's signature changes, and wires survive by pin name.

## Signals

<a id="signal-then"></a>
### **then**()

Fires after the function returned.

