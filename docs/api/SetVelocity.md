# SetVelocity

**Inherits:** [FlowNode](FlowNode.md)

Sets the velocity of a scene object.

## Description

Sets the physics velocity of the object named [`in_object`](#member-in_object).

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_object](#member-in_object) |  |
| `vec3` | [in_velocity](#member-in_velocity) | `(0, 0, 0)` |

## Property Descriptions

<a id="member-in_object"></a>
### in_object: `string`

*Setter:* `input` · *Getter:* `-`

Name of the scene object to modify, as returned by [`CreateObject.out_object`](CreateObject.md#member-out_object).

<a id="member-in_velocity"></a>
### in_velocity: `vec3` = `(0, 0, 0)`

*Setter:* `input` · *Getter:* `-`

The new velocity, in units per second.

