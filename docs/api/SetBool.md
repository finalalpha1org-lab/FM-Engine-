# SetBool

**Inherits:** [FlowNode](FlowNode.md)

Writes a bool to the blackboard.

## Description

Stores [`in_value`](#member-in_value) in the variable [`in_name`](#member-in_name). Read it back with [GetBool](GetBool.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |
| `bool` | [in_value](#member-in_value) | `false` |
| `string` | [out_name](#member-out_name) |  |

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the blackboard variable (or array) to access.

<a id="member-in_value"></a>
### in_value: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

The value to store.

<a id="member-out_name"></a>
### out_name: `string`

*Setter:* `-` · *Getter:* `output`

The variable name, passed through so the write can be chained.

