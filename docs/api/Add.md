# Add

**Inherits:** [FlowNode](FlowNode.md)

Adds two floats.

## Description

Outputs [`in_a`](#member-in_a) + [`in_b`](#member-in_b). Pure node: it is evaluated whenever its result is needed.

## Properties

| Type | Name | Default |
|---|---|---|
| `float` | [in_a](#member-in_a) | `0` |
| `float` | [in_b](#member-in_b) | `0` |
| `float` | [out_result](#member-out_result) |  |

## Property Descriptions

<a id="member-in_a"></a>
### in_a: `float` = `0`

*Setter:* `input` · *Getter:* `-`

First operand.

<a id="member-in_b"></a>
### in_b: `float` = `0`

*Setter:* `input` · *Getter:* `-`

Second operand.

<a id="member-out_result"></a>
### out_result: `float`

*Setter:* `-` · *Getter:* `output`

The result, updated every time the node runs.

