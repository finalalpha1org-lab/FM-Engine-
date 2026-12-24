# GetBool

**Inherits:** [FlowNode](FlowNode.md)

Reads a bool from the blackboard.

## Description

Outputs `false` when the variable is unset.

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |
| `bool` | [out_value](#member-out_value) |  |

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the blackboard variable (or array) to access.

<a id="member-out_value"></a>
### out_value: `bool`

*Setter:* `-` · *Getter:* `output`

The value that was read or written.

