# Loop

**Inherits:** [FlowNode](FlowNode.md)

Counts iterations across runs (data-flow style).

## Description

Every run outputs the current [`out_iteration`](#member-out_iteration) and advances it, until [`in_iterations`](#member-in_iterations) is reached; then [`out_done`](#member-out_done) becomes true. [`in_trigger`](#member-in_trigger) restarts the count. Exec-pin graphs should use [ForLoop](ForLoop.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `int` | [in_iterations](#member-in_iterations) | `0` |
| `bool` | [in_trigger](#member-in_trigger) | `false` |
| `bool` | [out_done](#member-out_done) |  |
| `int` | [out_iteration](#member-out_iteration) |  |

## Property Descriptions

<a id="member-in_iterations"></a>
### in_iterations: `int` = `0`

*Setter:* `input` · *Getter:* `-`

How many iterations to count.

<a id="member-in_trigger"></a>
### in_trigger: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

Restarts counting from zero.

<a id="member-out_done"></a>
### out_done: `bool`

*Setter:* `-` · *Getter:* `output`

`true` once all iterations have been counted.

<a id="member-out_iteration"></a>
### out_iteration: `int`

*Setter:* `-` · *Getter:* `output`

Index of the current iteration.

