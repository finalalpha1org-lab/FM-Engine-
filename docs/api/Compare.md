# Compare

**Inherits:** [FlowNode](FlowNode.md)

Compares two floats with a chosen operator.

## Description

Outputs the result of `a op b`. [`in_op`](#member-in_op) must be one of `==`, `!=`, `<`, `<=`, `>` or `>=`; any other value yields `false`.

## Properties

| Type | Name | Default |
|---|---|---|
| `float` | [in_a](#member-in_a) | `0` |
| `float` | [in_b](#member-in_b) | `0` |
| `string` | [in_op](#member-in_op) |  |
| `bool` | [out_result](#member-out_result) |  |

## Property Descriptions

<a id="member-in_a"></a>
### in_a: `float` = `0`

*Setter:* `input` · *Getter:* `-`

First operand.

<a id="member-in_b"></a>
### in_b: `float` = `0`

*Setter:* `input` · *Getter:* `-`

Second operand.

<a id="member-in_op"></a>
### in_op: `string`

*Setter:* `input` · *Getter:* `-`

The comparison operator, as text.

<a id="member-out_result"></a>
### out_result: `bool`

*Setter:* `-` · *Getter:* `output`

`true` when the comparison holds.

