# EmitEvent

**Inherits:** [FlowNode](FlowNode.md)

Raises a custom event.

## Description

Synchronously runs every [Event](Event.md) node named [`in_name`](#member-in_name), passing [`in_payload`](#member-in_payload), and then continues from [`then`](#signal-then).

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |
| `float` | [in_payload](#member-in_payload) | `0` |

## Signals

<a id="signal-then"></a>
### **then**()

Fires when the node has finished.

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the event to raise.

<a id="member-in_payload"></a>
### in_payload: `float` = `0`

*Setter:* `input` · *Getter:* `-`

A number delivered to [`Event.out_payload`](Event.md#member-out_payload).

