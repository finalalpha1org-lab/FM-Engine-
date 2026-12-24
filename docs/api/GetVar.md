# GetVar

**Inherits:** [FlowNode](FlowNode.md)

Reads a typed graph variable.

## Description

The output pin takes the type declared for the variable in the graph (Orchestrator variable_get).

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_name](#member-in_name) |  |
| `float` | [out_value](#member-out_value) |  |

## Property Descriptions

<a id="member-in_name"></a>
### in_name: `string`

*Setter:* `input` · *Getter:* `-`

Name of the blackboard variable (or array) to access.

<a id="member-out_value"></a>
### out_value: `float`

*Setter:* `-` · *Getter:* `output`

The value that was read or written.

