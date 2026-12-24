# Select

**Inherits:** [FlowNode](FlowNode.md)

Chooses one of two values.

## Description

Outputs [`in_a`](#member-in_a) when [`in_pick_a`](#member-in_pick_a) is true, otherwise [`in_b`](#member-in_b). Pins accept any type.

## Properties

| Type | Name | Default |
|---|---|---|
| `any` | [in_a](#member-in_a) | `(none)` |
| `any` | [in_b](#member-in_b) | `(none)` |
| `bool` | [in_pick_a](#member-in_pick_a) | `false` |
| `any` | [out_result](#member-out_result) |  |

## Property Descriptions

<a id="member-in_a"></a>
### in_a: `any` = `(none)`

*Setter:* `input` · *Getter:* `-`

Value used when [`in_pick_a`](#member-in_pick_a) is true.

<a id="member-in_b"></a>
### in_b: `any` = `(none)`

*Setter:* `input` · *Getter:* `-`

Value used otherwise.

<a id="member-in_pick_a"></a>
### in_pick_a: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

Which value to pick.

<a id="member-out_result"></a>
### out_result: `any`

*Setter:* `-` · *Getter:* `output`

The selected value.

