# ExecDelay

**Inherits:** [FlowNode](FlowNode.md)

Waits a number of seconds, then continues.

## Description

A latent node: [`then`](#signal-then) fires after [`in_duration`](#member-in_duration) seconds of executor time. Triggering again while it is waiting is ignored, as with Blueprint Delay.

## Properties

| Type | Name | Default |
|---|---|---|
| `float` | [in_duration](#member-in_duration) | `1` |

## Signals

<a id="signal-then"></a>
### **then**()

Fires when the node has finished.

## Property Descriptions

<a id="member-in_duration"></a>
### in_duration: `float` = `1`

*Setter:* `input` · *Getter:* `-`

Seconds to wait.

