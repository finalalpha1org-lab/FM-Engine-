# FormatNumber

**Inherits:** [FlowNode](FlowNode.md)

Formats a number after a text prefix.

## Description

Outputs [`in_prefix`](#member-in_prefix) followed by [`in_value`](#member-in_value). Whole numbers are printed without decimals (`3` rather than `3.000000`), which makes this the node to use for score and health labels.

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_prefix](#member-in_prefix) |  |
| `float` | [in_value](#member-in_value) | `0` |
| `string` | [out_text](#member-out_text) |  |

## Property Descriptions

<a id="member-in_prefix"></a>
### in_prefix: `string`

*Setter:* `input` · *Getter:* `-`

Text placed before the number, for example `"Score: "`.

<a id="member-in_value"></a>
### in_value: `float` = `0`

*Setter:* `input` · *Getter:* `-`

The number to format.

<a id="member-out_text"></a>
### out_text: `string`

*Setter:* `-` · *Getter:* `output`

The formatted text.

