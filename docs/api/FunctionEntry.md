# FunctionEntry

**Inherits:** [FlowNode](FlowNode.md)

Start of a function body.

## Description

Every function graph has exactly one entry node. [`then`](#signal-then) starts the body, and each parameter of the function appears as a data output carrying the argument passed by the [CallFunction](CallFunction.md) node. The pins are rebuilt when the signature changes, and wires on parameters that still exist are kept.

## Signals

<a id="signal-then"></a>
### **then**()

Starts the function body.

