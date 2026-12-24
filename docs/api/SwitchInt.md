# SwitchInt

**Inherits:** [FlowNode](FlowNode.md)

Chooses an exec output by integer value.

## Description

Continues from the output whose case equals [`in_value`](#member-in_value), or from [`default`](#signal-default) when no case matches. Cases are edited in the node (Orchestrator switch_integer).

## Properties

| Type | Name | Default |
|---|---|---|
| `int` | [in_value](#member-in_value) | `0` |

## Signals

<a id="signal-0"></a>
### **0**()

Taken when the value is `0` (default case list).

<a id="signal-1"></a>
### **1**()

Taken when the value is `1`.

<a id="signal-2"></a>
### **2**()

Taken when the value is `2`.

<a id="signal-default"></a>
### **default**()

Taken when no case matches.

## Property Descriptions

<a id="member-in_value"></a>
### in_value: `int` = `0`

*Setter:* `input` · *Getter:* `-`

The value to match.

