# SetVec3

**Inherits:** [FlowNode](FlowNode.md)

Writes a vec3 to the blackboard.

## Description

Stores [`in_value`](#member-in_value) in the variable [`in_name`](#member-in_name). Read it back with [GetVec3](GetVec3.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |
| `vec3` | [in_value](#member-in_value) | `(0, 0, 0)` |
| `string` | [out_name](#member-out_name) |  |

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the blackboard variable (or array) to access.

<a id="member-in_value"></a>
### in_value: `vec3` = `(0, 0, 0)`

*Setter:* `input` · *Getter:* `-`

The value to store.

<a id="member-out_name"></a>
### out_name: `string`

*Setter:* `-` · *Getter:* `output`

The variable name, passed through so the write can be chained.

