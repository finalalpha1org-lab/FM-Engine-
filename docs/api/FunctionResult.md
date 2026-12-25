# FunctionResult

**Inherits:** [FlowNode](FlowNode.md)

Returns from a function.

## Description

Reaching this node ends the call. Its data inputs, one per return value, become the outputs of the calling [CallFunction](CallFunction.md) node. A body may have several Return nodes, as in Unreal; a body that finishes without reaching one returns the declared default values.

