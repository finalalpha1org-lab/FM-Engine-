# ExecSequence

**Inherits:** [FlowNode](FlowNode.md)

Runs several exec outputs in order.

## Description

Runs [`then_0`](#signal-then_0) to completion, then [`then_1`](#signal-then_1), and so on. [`out_index`](#member-out_index) tells downstream nodes which step is running.

## Properties

| Type | Name | Default |
|---|---|---|
| `int` | [out_index](#member-out_index) |  |

## Signals

<a id="signal-then_0"></a>
### **then_0**()

First step.

<a id="signal-then_1"></a>
### **then_1**()

Second step.

<a id="signal-then_2"></a>
### **then_2**()

Third step.

## Property Descriptions

<a id="member-out_index"></a>
### out_index: `int`

*Setter:* `-` · *Getter:* `output`

Index of the step being run.

