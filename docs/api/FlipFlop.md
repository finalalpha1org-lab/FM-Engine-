# FlipFlop

**Inherits:** [FlowNode](FlowNode.md)

Toggles a bool on every trigger.

## Description

Each triggered run inverts [`out_output`](#member-out_output). Exec-pin version: [ExecFlipFlop](ExecFlipFlop.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `bool` | [in_trigger](#member-in_trigger) | `false` |
| `bool` | [out_output](#member-out_output) |  |

## Property Descriptions

<a id="member-in_trigger"></a>
### in_trigger: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

Pulse input: the node acts on runs where this is `true`.

<a id="member-out_output"></a>
### out_output: `bool`

*Setter:* `-` · *Getter:* `output`

The current state.

