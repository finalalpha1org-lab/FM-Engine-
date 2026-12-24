# SetString

**Inherits:** [FlowNode](FlowNode.md)

Writes a string to the blackboard.

## Description

Stores [`in_value`](#member-in_value) in the variable [`in_name`](#member-in_name). Read it back with [GetString](GetString.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |
| `string` | [in_value](#member-in_value) |  |
| `string` | [out_name](#member-out_name) |  |

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the blackboard variable (or array) to access.

<a id="member-in_value"></a>
### in_value: `string`

*Setter:* `input` · *Getter:* `-`

The value to store.

<a id="member-out_name"></a>
### out_name: `string`

*Setter:* `-` · *Getter:* `output`

The variable name, passed through so the write can be chained.

