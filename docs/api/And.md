# And

**Inherits:** [FlowNode](FlowNode.md)

Logical AND of two bools.

## Description

Outputs `true` only when both inputs are `true`.

## Properties

| Type | Name | Default |
|---|---|---|
| `bool` | [in_a](#member-in_a) | `false` |
| `bool` | [in_b](#member-in_b) | `false` |
| `bool` | [out_result](#member-out_result) |  |

## Property Descriptions

<a id="member-in_a"></a>
### in_a: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

First operand.

<a id="member-in_b"></a>
### in_b: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

Second operand.

<a id="member-out_result"></a>
### out_result: `bool`

*Setter:* `-` · *Getter:* `output`

The result, updated every time the node runs.

