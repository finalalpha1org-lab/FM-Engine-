# GetArray

**Inherits:** [FlowNode](FlowNode.md)

Reads an element of a named array.

## Description

Out-of-range indices output `0`.

## Properties

| Type | Name | Default |
|---|---|---|
| `int` | [in_index](#member-in_index) | `0` |
| `string` | [in_name](#member-in_name) |  |
| `float` | [out_value](#member-out_value) |  |

## Property Descriptions

<a id="member-in_index"></a>
### in_index: `int` = `0`

*Setter:* `input` · *Getter:* `-`

Zero-based index.

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the array.

<a id="member-out_value"></a>
### out_value: `float`

*Setter:* `-` · *Getter:* `output`

The element at [`in_index`](#member-in_index).

