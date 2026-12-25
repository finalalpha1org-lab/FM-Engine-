# DoOnce

**Inherits:** [FlowNode](FlowNode.md)

Passes a trigger through only once until reset.

## Description

[`out_execute`](#member-out_execute) is `true` on the first triggered run only. Set [`in_reset`](#member-in_reset) to allow it again. Exec-pin version: [ExecDoOnce](ExecDoOnce.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `bool` | [in_reset](#member-in_reset) | `false` |
| `bool` | [in_trigger](#member-in_trigger) | `false` |
| `bool` | [out_execute](#member-out_execute) |  |

## Property Descriptions

<a id="member-in_reset"></a>
### in_reset: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

Re-arms the node.

<a id="member-in_trigger"></a>
### in_trigger: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

Pulse input: the node acts on runs where this is `true`.

<a id="member-out_execute"></a>
### out_execute: `bool`

*Setter:* `-` · *Getter:* `output`

`true` for the single run that passed.

