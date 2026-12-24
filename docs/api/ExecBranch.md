# ExecBranch

**Inherits:** [FlowNode](FlowNode.md)

If/else on exec pins.

## Description

Continues from [`true`](#signal-true) or [`false`](#signal-false) depending on [`in_condition`](#member-in_condition), then from [`done`](#signal-done) once that branch has finished.

## Properties

| Type | Name | Default |
|---|---|---|
| `bool` | [in_condition](#member-in_condition) | `false` |

## Signals

<a id="signal-done"></a>
### **done**()

Runs after the taken branch completes.

<a id="signal-false"></a>
### **false**()

Runs when the condition is false.

<a id="signal-true"></a>
### **true**()

Runs when the condition is true.

## Property Descriptions

<a id="member-in_condition"></a>
### in_condition: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

The condition to test.

