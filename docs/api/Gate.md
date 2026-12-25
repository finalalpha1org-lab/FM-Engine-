# Gate

**Inherits:** [FlowNode](FlowNode.md)

Lets control and a value through only while enabled.

## Description

Nodes wired to [`execute`](#signal-execute) are skipped while [`in_enable`](#member-in_enable) is false. [`in_value`](#member-in_value) is passed to [`out_out`](#member-out_out) unchanged, whatever its type.

## Properties

| Type | Name | Default |
|---|---|---|
| `bool` | [in_enable](#member-in_enable) | `false` |
| `any` | [in_value](#member-in_value) | `(none)` |
| `any` | [out_out](#member-out_out) |  |

## Signals

<a id="signal-execute"></a>
### **execute**()

Active only while the gate is open.

## Property Descriptions

<a id="member-in_enable"></a>
### in_enable: `bool` = `false`

*Setter:* `input` · *Getter:* `-`

Opens the gate.

<a id="member-in_value"></a>
### in_value: `any` = `(none)`

*Setter:* `input` · *Getter:* `-`

Any value to pass through.

<a id="member-out_out"></a>
### out_out: `any`

*Setter:* `-` · *Getter:* `output`

The passed-through value.

