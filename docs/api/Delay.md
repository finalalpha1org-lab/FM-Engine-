# Delay

**Inherits:** [FlowNode](FlowNode.md)

Raises a flag after a time has elapsed (data-flow style).

## Description

A run with [`in_trigger`](#member-in_trigger) starts the timer. Every run adds [`in_time`](#member-in_time) (usually the frame delta) until [`in_duration`](#member-in_duration) is reached; [`out_trigger`](#member-out_trigger) is then true for one run. Exec-pin version: [ExecDelay](ExecDelay.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `float` | [in_duration](#member-in_duration) | `0` |
| `float` | [in_time](#member-in_time) | `0` |
| `bool` | [in_trigger](#member-in_trigger) | `false` |
| `bool` | [out_trigger](#member-out_trigger) |  |

## Property Descriptions

<a id="member-in_duration"></a>
### in_duration: `float` = `0`

*Setter:* `input` · *Getter:* `-`

Seconds to wait.

<a id="member-in_time"></a>
### in_time: `float` = `0`

*Setter:* `input` · *Getter:* `-`

Time to add on each run, typically [`Event.out_delta`](Event.md#member-out_delta).

<a id="member-in_trigger"></a>
### in_trigger: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

Pulse input: the node acts on runs where this is `true`.

<a id="member-out_trigger"></a>
### out_trigger: `bool`

*Setter:* `-` · *Getter:* `output`

`true` on the run where the delay finishes.

