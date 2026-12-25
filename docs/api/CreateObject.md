# CreateObject

**Inherits:** [FlowNode](FlowNode.md)

Creates a new object in the scene.

## Description

Adds a game object named [`in_name`](#member-in_name) to the current scene. Does nothing when the graph runs without a scene.

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |
| `string` | [out_object](#member-out_object) |  |

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name for the new object. Defaults to `"object"` when empty.

<a id="member-out_object"></a>
### out_object: `string`

*Setter:* `-` · *Getter:* `output`

The name of the created object, to wire into [`SetPosition.in_object`](SetPosition.md#member-in_object) and similar pins.

