# ExecFlipFlop

**Inherits:** [FlowNode](FlowNode.md)

Alternates between two exec outputs.

## Description

The first run continues from [`a`](#signal-a), the second from [`b`](#signal-b), and so on.

## Properties

| Type | Name | Default |
|---|---|---|
| `bool` | [out_isa](#member-out_isa) |  |

## Signals

<a id="signal-a"></a>
### **a**()

Taken on odd runs.

<a id="signal-b"></a>
### **b**()

Taken on even runs.

## Property Descriptions

<a id="member-out_isa"></a>
### out_isa: `bool`

*Setter:* `-` · *Getter:* `output`

`true` when the last run took [`a`](#signal-a).

