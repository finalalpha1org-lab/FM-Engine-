# Step 09 — Input State System (engine/platform)

**Status:** Done
**Phase:** 2 — Platform & Windowing Abstraction

## What was done
- Added `engine/platform/Input.h`:
  - `KeyCode` enum — letters, digits, space, enter, escape, arrows,
    modifiers.
  - `InputState` — raw current input state:
    - keyboard: `keyDown()` / `keyUp()` / `isKeyDown()`
    - mouse: position, buttons (`isMouseButtonDown()`), wheel delta
    - touch: per-index touch points (`setTouch()`, `isTouchActive()`)
    - `clearFrame()` — resets the whole state for the next frame
  - `ActionMapping` — binds named actions ("jump", "move_forward") to
    keys and checks them against the state (`bind()`, `isActionDown()`).
- Platform backends will fill `InputState` from OS events later; the
  engine reads it and uses `ActionMapping` for gameplay actions.

## Verification
- Input test (temporary, in /tmp): key press/release, action binding
  checks (jump/fire/unknown), mouse position/buttons/wheel, touch point,
  and clearFrame all behave correctly (exit 0).
- Fixed during testing: `clearFrame()` used a brace-list assignment on a
  `std::map` — replaced with direct per-button assignment.
- CMake build + demo run: OK (no regression).
