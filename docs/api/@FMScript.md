# @FMScript

Built-in functions available in every FM Script.

## Description

These functions are always in scope. Wrong argument counts return `0` (or `false`) instead of raising an error, matching the interpreter's forgiving numeric model. Games add more with `ScriptInterpreter::registerFunction`; they then appear here the next time `fm_doctool` runs.

```fmscript
let speed = clamp(input * 10, 0, 100)
print(upper("score: ") + str(round(speed)))
```


## Methods

| Returns | Signature |
|---|---|
| `Variant` | [abs](#method-abs)(...) vararg |
| `Variant` | [ceil](#method-ceil)(...) vararg |
| `Variant` | [clamp](#method-clamp)(...) vararg |
| `Variant` | [contains](#method-contains)(...) vararg |
| `Variant` | [cos](#method-cos)(...) vararg |
| `Variant` | [floor](#method-floor)(...) vararg |
| `Variant` | [fm_abs](#method-fm_abs)(...) vararg |
| `Variant` | [fm_clamp](#method-fm_clamp)(...) vararg |
| `Variant` | [fm_contains](#method-fm_contains)(...) vararg |
| `Variant` | [fm_len](#method-fm_len)(...) vararg |
| `Variant` | [fm_lower](#method-fm_lower)(...) vararg |
| `Variant` | [fm_max](#method-fm_max)(...) vararg |
| `Variant` | [fm_min](#method-fm_min)(...) vararg |
| `Variant` | [fm_sqrt](#method-fm_sqrt)(...) vararg |
| `Variant` | [fm_upper](#method-fm_upper)(...) vararg |
| `Variant` | [len](#method-len)(...) vararg |
| `Variant` | [lower](#method-lower)(...) vararg |
| `Variant` | [max](#method-max)(...) vararg |
| `Variant` | [min](#method-min)(...) vararg |
| `Variant` | [pow](#method-pow)(...) vararg |
| `Variant` | [round](#method-round)(...) vararg |
| `Variant` | [sin](#method-sin)(...) vararg |
| `Variant` | [sqrt](#method-sqrt)(...) vararg |
| `Variant` | [str](#method-str)(...) vararg |
| `Variant` | [upper](#method-upper)(...) vararg |

## Method Descriptions

<a id="method-abs"></a>
### `Variant` **abs**(...) vararg

Returns the absolute value of `x`.

<a id="method-ceil"></a>
### `Variant` **ceil**(...) vararg

Rounds `x` up to a whole number.

<a id="method-clamp"></a>
### `Variant` **clamp**(...) vararg

Returns `x` limited to the range `lo`..`hi`: `clamp(x, lo, hi)`.

<a id="method-contains"></a>
### `Variant` **contains**(...) vararg

Returns `true` when the first text contains the second.

<a id="method-cos"></a>
### `Variant` **cos**(...) vararg

Cosine of `x` in radians.

<a id="method-floor"></a>
### `Variant` **floor**(...) vararg

Rounds `x` down to a whole number.

<a id="method-fm_abs"></a>
### `Variant` **fm_abs**(...) vararg

Alias of [`abs()`](#method-abs), the name emitted by the FM Script to C++ generator.

<a id="method-fm_clamp"></a>
### `Variant` **fm_clamp**(...) vararg

Alias of [`clamp()`](#method-clamp), the name emitted by the FM Script to C++ generator.

<a id="method-fm_contains"></a>
### `Variant` **fm_contains**(...) vararg

Alias of [`contains()`](#method-contains), the name emitted by the FM Script to C++ generator.

<a id="method-fm_len"></a>
### `Variant` **fm_len**(...) vararg

Alias of [`len()`](#method-len), the name emitted by the FM Script to C++ generator.

<a id="method-fm_lower"></a>
### `Variant` **fm_lower**(...) vararg

Alias of [`lower()`](#method-lower), the name emitted by the FM Script to C++ generator.

<a id="method-fm_max"></a>
### `Variant` **fm_max**(...) vararg

Alias of [`max()`](#method-max), the name emitted by the FM Script to C++ generator.

<a id="method-fm_min"></a>
### `Variant` **fm_min**(...) vararg

Alias of [`min()`](#method-min), the name emitted by the FM Script to C++ generator.

<a id="method-fm_sqrt"></a>
### `Variant` **fm_sqrt**(...) vararg

Alias of [`sqrt()`](#method-sqrt), the name emitted by the FM Script to C++ generator.

<a id="method-fm_upper"></a>
### `Variant` **fm_upper**(...) vararg

Alias of [`upper()`](#method-upper), the name emitted by the FM Script to C++ generator.

<a id="method-len"></a>
### `Variant` **len**(...) vararg

Length of the text form of the argument.

<a id="method-lower"></a>
### `Variant` **lower**(...) vararg

Returns the text in lower case.

<a id="method-max"></a>
### `Variant` **max**(...) vararg

Returns the larger of `a` and `b`. Takes exactly two arguments.

<a id="method-min"></a>
### `Variant` **min**(...) vararg

Returns the smaller of `a` and `b`. Takes exactly two arguments.

<a id="method-pow"></a>
### `Variant` **pow**(...) vararg

Returns `base` raised to `exp`.

<a id="method-round"></a>
### `Variant` **round**(...) vararg

Rounds `x` to the nearest whole number (halves away from zero).

<a id="method-sin"></a>
### `Variant` **sin**(...) vararg

Sine of `x` in radians.

<a id="method-sqrt"></a>
### `Variant` **sqrt**(...) vararg

Returns the square root of `x`.

<a id="method-str"></a>
### `Variant` **str**(...) vararg

Converts a value to text.

<a id="method-upper"></a>
### `Variant` **upper**(...) vararg

Returns the text in upper case.

