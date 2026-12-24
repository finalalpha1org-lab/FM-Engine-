# SwitchString

**Inherits:** [FlowNode](FlowNode.md)

Chooses an exec output by string value.

## Description

Continues from the output whose case equals [`in_value`](#member-in_value), or from [`default`](#signal-default). Add cases in the node.

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_value](#member-in_value) |  |

## Signals

<a id="signal-default"></a>
### **default**()

Taken when no case matches.

## Property Descriptions

<a id="member-in_value"></a>
### in_value: `string`

*Setter:* `input` · *Getter:* `-`

The text to match.

