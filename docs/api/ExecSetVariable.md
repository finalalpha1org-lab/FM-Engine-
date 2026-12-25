# ExecSetVariable

**Inherits:** [FlowNode](FlowNode.md)

Sets a float variable in execution order.

## Description

Writes [`in_value`](#member-in_value) to the blackboard variable [`in_name`](#member-in_name), then continues.

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |
| `float` | [in_value](#member-in_value) | `0` |
| `float` | [out_value](#member-out_value) |  |

## Signals

<a id="signal-then"></a>
### **then**()

Fires when the node has finished.

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the blackboard variable (or array) to access.

<a id="member-in_value"></a>
### in_value: `float` = `0`

*Setter:* `input` · *Getter:* `-`

The value to store.

<a id="member-out_value"></a>
### out_value: `float`

*Setter:* `-` · *Getter:* `output`

The value that was read or written.

