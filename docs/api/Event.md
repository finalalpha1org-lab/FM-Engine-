# Event

**Inherits:** [FlowNode](FlowNode.md)

Entry point of an exec chain.

## Description

When the event named [`in_name`](#member-in_name) fires, execution starts at [`then`](#signal-then). The engine fires `"Start"` once and per-frame events every tick; [EmitEvent](EmitEvent.md) fires custom ones.

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) | `Start` |
| `float` | [out_delta](#member-out_delta) |  |
| `float` | [out_payload](#member-out_payload) |  |

## Signals

<a id="signal-then"></a>
### **then**()

Fires when the event is raised.

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string` = `Start`

*Setter:* `input` · *Getter:* `-`

The event to listen for. Defaults to `"Start"`.

<a id="member-out_delta"></a>
### out_delta: `float`

*Setter:* `-` · *Getter:* `output`

Frame time in seconds for this run.

<a id="member-out_payload"></a>
### out_payload: `float`

*Setter:* `-` · *Getter:* `output`

The payload passed by [`EmitEvent.in_payload`](EmitEvent.md#member-in_payload).

