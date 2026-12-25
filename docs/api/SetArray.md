# SetArray

**Inherits:** [FlowNode](FlowNode.md)

Writes an element of a named array.

## Description

Out-of-range indices are ignored; use [PushArray](PushArray.md) to grow the array.

## Properties

| Type | Name | Default |
|---|---|---|
| `int` | [in_index](#member-in_index) | `0` |
| `string` | [in_name](#member-in_name) |  |
| `float` | [in_value](#member-in_value) | `0` |

## Property Descriptions

<a id="member-in_index"></a>
### in_index: `int` = `0`

*Setter:* `input` · *Getter:* `-`

Zero-based index.

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the array.

<a id="member-in_value"></a>
### in_value: `float` = `0`

*Setter:* `input` · *Getter:* `-`

The value to store.

