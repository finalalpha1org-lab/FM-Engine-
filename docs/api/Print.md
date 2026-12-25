# Print

**Inherits:** [FlowNode](FlowNode.md)

Prints a message and a number to the console.

## Description

Writes [`in_message`](#member-in_message) (when not empty) and [`in_value`](#member-in_value) to standard output. Exec-pin version: [ExecPrint](ExecPrint.md).

## Properties

| Type | Name | Default |
|---|---|---|
| `string` | [in_message](#member-in_message) |  |
| `float` | [in_value](#member-in_value) | `0` |

## Property Descriptions

<a id="member-in_message"></a>
### in_message: `string`

*Setter:* `input` · *Getter:* `-`

Text to print.

<a id="member-in_value"></a>
### in_value: `float` = `0`

*Setter:* `input` · *Getter:* `-`

Number printed on its own line.

