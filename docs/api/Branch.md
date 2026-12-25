# Branch

**Inherits:** [FlowNode](FlowNode.md)

Splits a bool into true/false flags (data-flow style).

## Description

Sets [`out_true`](#member-out_true) or [`out_false`](#member-out_false) from [`in_condition`](#member-in_condition). For exec-pin graphs use [ExecBranch](ExecBranch.md) instead.

## Properties

| Type | Name | Default |
|---|---|---|
| `bool` | [in_condition](#member-in_condition) | `false` |
| `bool` | [out_false](#member-out_false) |  |
| `bool` | [out_true](#member-out_true) |  |

## Property Descriptions

<a id="member-in_condition"></a>
### in_condition: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

The condition to test.

<a id="member-out_false"></a>
### out_false: `bool`

*Setter:* `-` · *Getter:* `output`

`true` when the condition is false.

<a id="member-out_true"></a>
### out_true: `bool`

*Setter:* `-` · *Getter:* `output`

`true` when the condition is true.

