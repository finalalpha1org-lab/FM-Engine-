# If

**Inherits:** [FlowNode](FlowNode.md)

Routes control to the true or false outputs.

## Description

Nodes wired to [`true`](#signal-true) run only when [`in_condition`](#member-in_condition) is true, nodes wired to [`false`](#signal-false) only when it is false. For exec-pin graphs use [ExecBranch](ExecBranch.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `bool` | [in_condition](#member-in_condition) | `false` |

## Signals

<a id="signal-false"></a>
### **false**()

Active when the condition is false.

<a id="signal-true"></a>
### **true**()

Active when the condition is true.

## Property Descriptions

<a id="member-in_condition"></a>
### in_condition: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

The condition to test.

