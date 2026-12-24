# SetVariable

**Inherits:** [FlowNode](FlowNode.md)

Writes a float to the blackboard.

## Description

Stores [`in_value`](#member-in_value) in the variable [`in_name`](#member-in_name). Exec-pin version: [ExecSetVariable](ExecSetVariable.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |
| `float` | [in_value](#member-in_value) | `0` |
| `string` | [out_name](#member-out_name) |  |

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the blackboard variable (or array) to access.

<a id="member-in_value"></a>
### in_value: `float` = `0`

*Setter:* `input` · *Getter:* `-`

The value to store.

<a id="member-out_name"></a>
### out_name: `string`

*Setter:* `-` · *Getter:* `output`

The variable name, passed through so the write can be chained.

