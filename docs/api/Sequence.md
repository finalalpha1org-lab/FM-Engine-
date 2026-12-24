# Sequence

**Inherits:** [FlowNode](FlowNode.md)

Activates its outputs one after another (data-flow style).

## Description

Each run with [`in_trigger`](#member-in_trigger) set activates the next output, starting at [`out_0`](#member-out_0). After the last output nothing fires. For exec-pin graphs use [ExecSequence](ExecSequence.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `bool` | [in_trigger](#member-in_trigger) | `false` |
| `bool` | [out_0](#member-out_0) |  |
| `bool` | [out_1](#member-out_1) |  |
| `bool` | [out_2](#member-out_2) |  |

## Property Descriptions

<a id="member-in_trigger"></a>
### in_trigger: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

Pulse input: the node acts on runs where this is `true`.

<a id="member-out_0"></a>
### out_0: `bool`

*Setter:* `-` · *Getter:* `output`

Active on the first trigger.

<a id="member-out_1"></a>
### out_1: `bool`

*Setter:* `-` · *Getter:* `output`

Active on the second trigger.

<a id="member-out_2"></a>
### out_2: `bool`

*Setter:* `-` · *Getter:* `output`

Active on the third trigger.

