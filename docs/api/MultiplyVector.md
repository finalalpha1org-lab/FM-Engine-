# MultiplyVector

**Inherits:** [FlowNode](FlowNode.md)

Scales a vec3 by a float.

## Description

Outputs [`in_vec`](#member-in_vec) * [`in_scale`](#member-in_scale).

## Properties

| Type | Name | Default |
|---|---|---|
| `float` | [in_scale](#member-in_scale) | `0` |
| `vec3` | [in_vec](#member-in_vec) | `(0, 0, 0)` |
| `vec3` | [out_result](#member-out_result) |  |

## Property Descriptions

<a id="member-in_scale"></a>
### in_scale: `float` = `0`

*Setter:* `input` · *Getter:* `-`

The scale factor. Note the default is `0`, so connect or set it.

<a id="member-in_vec"></a>
### in_vec: `vec3` = `(0, 0, 0)`

*Setter:* `input` · *Getter:* `-`

The vector to scale.

<a id="member-out_result"></a>
### out_result: `vec3`

*Setter:* `-` · *Getter:* `output`

The result, updated every time the node runs.

