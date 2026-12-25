# FM Engine class reference

FM's API documentation works the way Godot's `doc/` folder does:

- **The engine generates the outline.** Classes, members, signals, defaults and type names come from the engine's own reflection data. Nobody types them by hand.
- **People write only the descriptions.**
- **Regenerating keeps the descriptions.** When the API changes, new items appear empty, removed items disappear, and existing descriptions stay.
- **CI rejects broken links.**

| Folder or file | What it holds |
|---|---|
| `docs/classes/*.xml` | The source of truth: one file per class, in Godot's class XML format. Edit the descriptions here. |
| `docs/class.xsd` | Schema for those files. It is Godot's `doc/class.xsd` (MIT), with method attributes also allowed on constructors, operators, annotations and signals. |
| `docs/api/*.md` | Generated Markdown pages plus `index.md`. Don't edit them; regenerate instead. |

## Commands

```sh
# Build the tool once (or use the fm_doctool CMake target)
g++ -std=c++17 -I . -I engine -I engine/core -I engine/scripting -I shared \
    -I engine/ecs -I engine/physics -I engine/audio -I engine/platform -I engine/rendering \
    -I engine/animation -I engine/editor -I engine/debug -I engine/media -I engine/asset \
    tools/fm_doctool.cpp -o fm_doctool

./fm_doctool                     # regenerate XML, render Markdown, print coverage
./fm_doctool --xml docs/classes  # only regenerate the XML outline (descriptions kept)
./fm_doctool --md docs/api       # only render Markdown
./fm_doctool --status            # coverage table (doc_status.py)
./fm_doctool --check             # exit 1 on broken references (CI)
```

## Where the outline comes from

| Source | Documented as | `api_type` |
|---|---|---|
| FM Flow node types (`flowNodeTypeNames()` + `createFlowNode`) | One class per node, inheriting `FlowNode`. Input pins become `in_*` members (default = unconnected value), data outputs become `out_*` members, exec outputs become signals. | `flow` |
| FM Script natives (`ScriptInterpreter::nativeNames()`) | Methods of `@FMScript` (Godot's `@GDScript`) | `script` |
| `ClassDB` (`docgen::addClassDB`) | Classes with their base class, properties (type and default) and methods. Changed defaults on inherited properties become `overrides` entries. | `core` |

Custom Flow nodes registered with `registerFlowNodeType` and functions added with `ScriptInterpreter::registerFunction` show up automatically the next time the tool runs.

## Writing descriptions

Descriptions use Godot's BBCode, so text written for one engine reads correctly in the other:

| Category | Tags |
|---|---|
| Formatting | `[b] [i] [u] [code] [kbd] [lb] [rb] [br] [url=…]…[/url] [center]` |
| Code blocks | `[codeblock lang=fmscript]…[/codeblock]` (also `[fmscript]`, `[cpp]`, `[gdscript]`, `[csharp]`) |
| Notes | `[note] [tip] [warning] [important]` |
| Cross-references | `[ClassName]`, `[method name]` or `[method Class.name]`, plus `[member]`, `[signal]`, `[constant]`, `[enum]`, `[constructor]`, `[operator]`, `[annotation]`, `[theme_item]`, `[param]` |

Every reference is checked. The checks match `make_rst.py`:

- Errors are reported for unresolved, empty or malformed (`A.B.C`) references, for `[param]` outside a method, and for links to an `overrides` member.
- Errors are reported for unknown types and enums, unbalanced tags, and bitfield/enum mismatches.
- A bare `[constant X]` falls back to `@GlobalScope`.
- Enum types resolve as `Class.Enum`, then `Variant.*`, then the current class, then `@GlobalScope`.

## Code

| Godot | FM |
|---|---|
| `core/doc_data.h` | `engine/core/DocData.h`: the `DocData::*Doc` structs, with Godot's sort rules |
| `editor/doc/doc_tools.cpp` | `engine/core/DocData.h`: `DocTools`, with `mergeFrom`, XML read/write and `saveClasses`/`loadClasses` |
| `doc/tools/doc_status.py` | `engine/core/DocData.h`: `DocStatusReport` (descriptions weighted ×10) |
| `doc/tools/make_rst.py` | `engine/editor/DocMarkdown.h`: renders Markdown and checks references |
| `main.cpp --doctool` | `engine/editor/DocGenerator.h` and `tools/fm_doctool.cpp` |
| `core/io/xml_parser.cpp` | `engine/core/XMLParser.h`. Now has entity unescaping, `FILE_EOF`, verbatim text nodes and `skipSection` |

## Compatibility check against Godot

`tests/doc_data_test` has 238 checks. If you set `FM_GODOT_DOC` to a `:`-separated list of Godot `doc_classes` folders, it also runs Godot's own class reference through FM. Result on the Godot master used here (1113 classes from `doc/`, `modules/` and `platform/`):

- **1112 files re-serialise byte for byte.** The odd one out, `VisionOSXRInterface.xml`, has an unescaped `>` that Godot's own writer would also rewrite.
- **All 1113 render with 0 reference errors.**
- **All files validate against `docs/class.xsd`.**

## Where FM differs from Godot

- **Constructor order:** Godot's comparison is not a valid ordering when two constructors both look like copy constructors (for example `Array(from)` and `Array(base, type, …)`). FM treats them as equal and uses a stable sort. The output is the same and the undefined behaviour is gone.
- **Coverage:** FM's coverage report also counts annotations.
- **Duplicate errors:** each error is reported once. Godot's script prints a separate copy whenever the same problem appears again (signatures appear in both the summary table and the detail section).
