# ExecPrint

**Inherits:** [FlowNode](FlowNode.md)

Logs a message in execution order.

## Description

Appends [`in_message`](#member-in_message) to the flow log (shown in the editor console and the debugger) and continues.

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_message](#member-in_message) |  |

## Signals

<a id="signal-then"></a>
### **then**()

Fires when the node has finished.

## Property Descriptions

<a id="member-in_message"></a>
### in_message: `string`

*Setter:* `input` · *Getter:* `-`

The message to log.

