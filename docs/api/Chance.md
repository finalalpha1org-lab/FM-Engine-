# Chance

**Inherits:** [FlowNode](FlowNode.md)

Randomly picks one of two exec outputs.

## Description

Continues from [`within`](#signal-within) with probability [`in_percent`](#member-in_percent) / 100, otherwise from [`outside`](#signal-outside).

## Properties

| Type | Name | Default |
|---|---|---|
| `float` | [in_percent](#member-in_percent) | `50` |

## Signals

<a id="signal-outside"></a>
### **outside**()

Taken otherwise.

<a id="signal-within"></a>
### **within**()

Taken with the given probability.

## Property Descriptions

<a id="member-in_percent"></a>
### in_percent: `float` = `50`

*Setter:* `input` · *Getter:* `-`

Probability, in percent, of taking [`within`](#signal-within).

