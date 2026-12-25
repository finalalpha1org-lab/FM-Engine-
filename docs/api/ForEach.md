# ForEach

**Inherits:** [FlowNode](FlowNode.md)

Iterates over a named array.

## Description

Runs [`body`](#signal-body) once per element of the array named [`in_array`](#member-in_array) (see [CreateArray](CreateArray.md)), then [`completed`](#signal-completed).

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_array](#member-in_array) |  |
| `float` | [out_element](#member-out_element) |  |
| `int` | [out_index](#member-out_index) |  |

## Signals

<a id="signal-aborted"></a>
### **aborted**()

Fires instead of [`completed`](#signal-completed) when the loop is stopped through its *break* exec input.

<a id="signal-body"></a>
### **body**()

Fires once per iteration. Execution returns to the loop when the branch connected here finishes.

<a id="signal-completed"></a>
### **completed**()

Fires once after the last iteration.

## Property Descriptions

<a id="member-in_array"></a>
### in_array: `string`

*Setter:* `input` · *Getter:* `-`

Name of the array to iterate.

<a id="member-out_element"></a>
### out_element: `float`

*Setter:* `-` · *Getter:* `output`

The current element.

<a id="member-out_index"></a>
### out_index: `int`

*Setter:* `-` · *Getter:* `output`

Index of the current element.

