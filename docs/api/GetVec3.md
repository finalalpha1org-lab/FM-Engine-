# GetVec3

**Inherits:** [FlowNode](FlowNode.md)

Reads a vec3 from the blackboard.

## Description

Outputs `(0, 0, 0)` when the variable is unset.

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |
| `vec3` | [out_value](#member-out_value) |  |

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the blackboard variable (or array) to access.

<a id="member-out_value"></a>
### out_value: `vec3`

*Setter:* `-` · *Getter:* `output`

The value that was read or written.

