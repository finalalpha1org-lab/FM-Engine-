# WhileLoop

**Inherits:** [FlowNode](FlowNode.md)

Loops while a condition holds.

## Description

Runs [`body`](#signal-body) repeatedly while [`in_condition`](#member-in_condition) is true, then [`completed`](#signal-completed). The executor step limit protects against infinite loops.

## Properties

| Type | Name | Default |
|---|---|---|
| `bool` | [in_condition](#member-in_condition) | `false` |

## Signals

<a id="signal-body"></a>
### **body**()

Fires once per iteration. Execution returns to the loop when the branch connected here finishes.

<a id="signal-completed"></a>
### **completed**()

Fires once after the last iteration.

## Property Descriptions

<a id="member-in_condition"></a>
### in_condition: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

The condition to test.

