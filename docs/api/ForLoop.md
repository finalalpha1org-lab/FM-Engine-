# ForLoop

**Inherits:** [FlowNode](FlowNode.md)

Counted loop on exec pins.

## Description

Runs [`body`](#signal-body) for every index from [`in_first`](#member-in_first) to [`in_last`](#member-in_last) **inclusive**, then [`completed`](#signal-completed).

## Properties

| Type | Name | Default |
|---|---|---|
| `int` | [in_first](#member-in_first) | `0` |
| `int` | [in_last](#member-in_last) | `0` |
| `int` | [out_index](#member-out_index) |  |

## Signals

<a id="signal-aborted"></a>
### **aborted**()

Fires instead of [`completed`](#signal-completed) when the loop is stopped through its *break* exec input.

<a id="signal-body"></a>
### **body**()

Fires once per iteration. Execution returns to the loop when the branch connected here finishes.

<a id="signal-completed"></a>
### **completed**()

Fires once after the last iteration.

## Property Descriptions

<a id="member-in_first"></a>
### in_first: `int` = `0`

*Setter:* `input` · *Getter:* `-`

First index.

<a id="member-in_last"></a>
### in_last: `int` = `0`

*Setter:* `input` · *Getter:* `-`

Last index (inclusive).

<a id="member-out_index"></a>
### out_index: `int`

*Setter:* `-` · *Getter:* `output`

The current index, valid while [`body`](#signal-body) runs.

