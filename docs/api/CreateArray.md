# CreateArray

**Inherits:** [FlowNode](FlowNode.md)

Creates an empty named array.

## Description

Arrays belong to the running graph context and are addressed by name. Running this node again clears the array. An empty name means `"array"`. Iterate arrays with [ForEach](ForEach.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the new array.

