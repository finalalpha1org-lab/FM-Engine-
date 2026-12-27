// ============================================================================
// FM Engine — Advanced FM Flow Visual Scripting Editor (web-preview/js/flow-editor.js)
// Easier than UE Blueprints yet richer in built-in gameplay nodes:
//   • 70+ categorized nodes (Events, Flow, Scene, Physics, Input, Math, Vector,
//     String, Logic, Variables, Audio/UI/Anim, Debug)
//   • Searchable Quick-Add Palette (button or double-click canvas)
//   • Graph Variables drawer (create variables, drop Get/Set nodes in 1 tap)
//   • Presets (Empty, Player Jump, Timer Pulse, Patrol AI)
//   • Pinch/wheel zoom, smooth pan, double-click wire disconnect, Undo/Redo
//   • Live execution pulse highlight + real scene mutation via onRunNode
//   • One-click "→ FM Script" export generating clean English-like FM Script
//   • NEVER sets inline display:flex so [hidden] always hides #flowws cleanly!
// ============================================================================
(function (global) {
  'use strict';

  const PIN_COLOR = {
    exec: '#f0f4fa',
    float: '#6cc788',
    int: '#4fd1c5',
    bool: '#ff6b6b',
    string: '#e879f9',
    vec3: '#e6b450',
    any: '#94a3b8',
  };

  const CAT_COLOR = {
    Events: '#8f303a',
    Flow: '#3b4f6b',
    Scene: '#47557a',
    Physics: '#2f6254',
    Input: '#704278',
    Math: '#3a5a3e',
    Vector: '#6b5324',
    String: '#6d3c6e',
    Logic: '#7d3b3b',
    Variables: '#3b5c74',
    'Audio & UI': '#52497a',
    Debug: '#2e5d50',
  };

  const E = (id, label) => ({ id, type: 'exec', label });
  const P = (id, type, label) => ({ id, type, label });

  const NODE_DEFS = {
    // ---- Events ----
    Event:          { cat: 'Events', desc: 'Generic entry event', ins: [], outs: [E('exec', 'Out')], defaults: { event: 'On Update' } },
    OnReady:        { cat: 'Events', desc: 'Runs once when scene starts', ins: [], outs: [E('exec', 'Then')], defaults: {} },
    OnUpdate:       { cat: 'Events', desc: 'Runs every frame with dt', ins: [], outs: [E('exec', 'Then'), P('dt', 'float', 'dt')], defaults: {} },
    OnKeyPressed:   { cat: 'Events', desc: 'Runs when a key is pressed', ins: [], outs: [E('exec', 'Pressed')], defaults: { key: 'space' } },
    OnTimer:        { cat: 'Events', desc: 'Runs when Timer finishes', ins: [], outs: [E('exec', 'Timeout')], defaults: { timer: 'Timer' } },
    OnCollision:    { cat: 'Events', desc: 'Runs on body collision', ins: [], outs: [E('exec', 'Hit'), P('other', 'string', 'Other')], defaults: { target: 'Wall' } },
    OnClicked:      { cat: 'Events', desc: 'Runs when node/button clicked', ins: [], outs: [E('exec', 'Clicked')], defaults: {} },
    CustomEvent:    { cat: 'Events', desc: 'Named custom event entry', ins: [], outs: [E('exec', 'Then')], defaults: { name: 'my_event' } },
    EmitEvent:      { cat: 'Events', desc: 'Emit signal to connected nodes', ins: [E('exec', 'In'), P('name', 'string', 'Event')], outs: [E('exec', 'Out')], defaults: { name: 'pulse' } },

    // ---- Flow Control ----
    Branch:         { cat: 'Flow', desc: 'If / Else branch', ins: [E('exec', 'In'), P('cond', 'bool', 'Condition')], outs: [E('true', 'True'), E('false', 'False')], defaults: {} },
    Sequence:       { cat: 'Flow', desc: 'Run outputs in order', ins: [E('exec', 'In')], outs: [E('then0', 'Then 0'), E('then1', 'Then 1'), E('then2', 'Then 2')], defaults: {} },
    ForLoop:        { cat: 'Flow', desc: 'Loop from Start to End', ins: [E('exec', 'In'), P('from', 'int', 'From'), P('to', 'int', 'To')], outs: [E('body', 'Loop Body'), P('index', 'int', 'Index'), E('done', 'Done')], defaults: { from: 1, to: 5 } },
    WhileLoop:      { cat: 'Flow', desc: 'Loop while Condition is true', ins: [E('exec', 'In'), P('cond', 'bool', 'Condition')], outs: [E('body', 'Body'), E('done', 'Done')], defaults: {} },
    RepeatN:        { cat: 'Flow', desc: 'Repeat N times easily', ins: [E('exec', 'In'), P('times', 'int', 'Times')], outs: [E('body', 'Do'), E('done', 'Done')], defaults: { times: 3 } },
    DoOnce:         { cat: 'Flow', desc: 'Only fire once until reset', ins: [E('exec', 'In'), E('reset', 'Reset')], outs: [E('exec', 'Out')], defaults: {} },
    FlipFlop:       { cat: 'Flow', desc: 'Alternate between A and B', ins: [E('exec', 'In')], outs: [E('a', 'A'), E('b', 'B'), P('isA', 'bool', 'Is A')], defaults: {} },
    Gate:           { cat: 'Flow', desc: 'Open/close exec flow gate', ins: [E('exec', 'Enter'), E('open', 'Open'), E('close', 'Close')], outs: [E('exec', 'Exit')], defaults: { open: 'true' } },
    SwitchInt:      { cat: 'Flow', desc: 'Route by integer value', ins: [E('exec', 'In'), P('value', 'int', 'Value')], outs: [E('c0', '0'), E('c1', '1'), E('def', 'Default')], defaults: { value: 0 } },
    Delay:          { cat: 'Flow', desc: 'Wait X seconds then continue', ins: [E('exec', 'In'), P('seconds', 'float', 'Seconds')], outs: [E('exec', 'After')], defaults: { seconds: 1.0 } },
    Reroute:        { cat: 'Flow', desc: 'Tidy wire junction', ins: [P('in', 'any', 'In')], outs: [P('out', 'any', 'Out')], defaults: {} },

    // ---- Scene & Transform ----
    GetPosition:    { cat: 'Scene', desc: 'Read selected node position', ins: [], outs: [P('pos', 'vec3', 'Position')], defaults: {} },
    SetPosition:    { cat: 'Scene', desc: 'Move selected node to Vec3', ins: [E('exec', 'In'), P('pos', 'vec3', 'Position')], outs: [E('exec', 'Out')], defaults: { pos: [0, 2, 0] } },
    MoveBy:         { cat: 'Scene', desc: 'Offset selected node position', ins: [E('exec', 'In'), P('offset', 'vec3', 'Offset')], outs: [E('exec', 'Out')], defaults: { offset: [0, 1, 0] } },
    SetRotation:    { cat: 'Scene', desc: 'Set node Euler rotation', ins: [E('exec', 'In'), P('rot', 'vec3', 'Degrees')], outs: [E('exec', 'Out')], defaults: { rot: [0, 45, 0] } },
    RotateBy:       { cat: 'Scene', desc: 'Spin node by Euler delta', ins: [E('exec', 'In'), P('delta', 'vec3', 'Degrees')], outs: [E('exec', 'Out')], defaults: { delta: [0, 15, 0] } },
    SetScale:       { cat: 'Scene', desc: 'Scale selected node', ins: [E('exec', 'In'), P('scale', 'vec3', 'Scale')], outs: [E('exec', 'Out')], defaults: { scale: [1.5, 1.5, 1.5] } },
    SetColor:       { cat: 'Scene', desc: 'Change node color (name/#hex)', ins: [E('exec', 'In'), P('color', 'string', 'Color')], outs: [E('exec', 'Out')], defaults: { color: 'gold' } },
    SetVisible:     { cat: 'Scene', desc: 'Show or hide selected node', ins: [E('exec', 'In'), P('visible', 'bool', 'Visible')], outs: [E('exec', 'Out')], defaults: { visible: 'true' } },
    SpawnNode:      { cat: 'Scene', desc: 'Create a new node in scene', ins: [E('exec', 'In'), P('type', 'string', 'NodeType'), P('name', 'string', 'Name')], outs: [E('exec', 'Out')], defaults: { type: 'MeshInstance3D', name: 'Spawned' } },
    DestroyNode:    { cat: 'Scene', desc: 'Delete selected node', ins: [E('exec', 'In')], outs: [E('exec', 'Out')], defaults: {} },

    // ---- Physics ----
    SetVelocity:    { cat: 'Physics', desc: 'Set body linear velocity', ins: [E('exec', 'In'), P('vel', 'vec3', 'Velocity')], outs: [E('exec', 'Out')], defaults: { vel: [0, 5, 0] } },
    ApplyImpulse:   { cat: 'Physics', desc: 'Apply instant impulse', ins: [E('exec', 'In'), P('impulse', 'vec3', 'Impulse')], outs: [E('exec', 'Out')], defaults: { impulse: [0, 8, 0] } },
    Jump:           { cat: 'Physics', desc: 'Simple upward jump force', ins: [E('exec', 'In'), P('force', 'float', 'Force')], outs: [E('exec', 'Out')], defaults: { force: 8 } },
    ApplyForce:     { cat: 'Physics', desc: 'Push body continuously', ins: [E('exec', 'In'), P('force', 'vec3', 'Force')], outs: [E('exec', 'Out')], defaults: { force: [0, 0, -5] } },
    SetGravity:     { cat: 'Physics', desc: 'Adjust world gravity', ins: [E('exec', 'In'), P('g', 'float', 'Gravity')], outs: [E('exec', 'Out')], defaults: { g: -9.81 } },

    // ---- Input ----
    IsKeyDown:      { cat: 'Input', desc: 'True if key is held', ins: [P('key', 'string', 'Key')], outs: [P('down', 'bool', 'Down')], defaults: { key: 'space' } },
    GetAxis:        { cat: 'Input', desc: '-1/0/+1 from negative/positive keys', ins: [P('neg', 'string', 'Neg'), P('pos', 'string', 'Pos')], outs: [P('axis', 'float', 'Axis')], defaults: { neg: 'a', pos: 'd' } },

    // ---- Math ----
    Number:         { cat: 'Math', desc: 'Constant number', ins: [], outs: [P('value', 'float', 'Value')], defaults: { value: 1 } },
    Add:            { cat: 'Math', desc: 'A + B', ins: [P('a', 'float', 'A'), P('b', 'float', 'B')], outs: [P('out', 'float', 'A+B')], defaults: { a: 1, b: 2 } },
    Subtract:       { cat: 'Math', desc: 'A - B', ins: [P('a', 'float', 'A'), P('b', 'float', 'B')], outs: [P('out', 'float', 'A-B')], defaults: { a: 5, b: 2 } },
    Multiply:       { cat: 'Math', desc: 'A × B', ins: [P('a', 'float', 'A'), P('b', 'float', 'B')], outs: [P('out', 'float', 'A×B')], defaults: { a: 2, b: 3 } },
    Divide:         { cat: 'Math', desc: 'A ÷ B', ins: [P('a', 'float', 'A'), P('b', 'float', 'B')], outs: [P('out', 'float', 'A÷B')], defaults: { a: 10, b: 2 } },
    Modulo:         { cat: 'Math', desc: 'Remainder A % B', ins: [P('a', 'float', 'A'), P('b', 'float', 'B')], outs: [P('out', 'float', 'A%B')], defaults: { a: 7, b: 3 } },
    Power:          { cat: 'Math', desc: 'A ^ B', ins: [P('a', 'float', 'Base'), P('b', 'float', 'Exp')], outs: [P('out', 'float', 'Out')], defaults: { a: 2, b: 3 } },
    Abs:            { cat: 'Math', desc: 'Absolute value', ins: [P('x', 'float', 'X')], outs: [P('out', 'float', '|X|')], defaults: { x: -5 } },
    Sqrt:           { cat: 'Math', desc: 'Square root', ins: [P('x', 'float', 'X')], outs: [P('out', 'float', '√X')], defaults: { x: 9 } },
    Sin:            { cat: 'Math', desc: 'Sine (radians)', ins: [P('x', 'float', 'Rad')], outs: [P('out', 'float', 'sin')], defaults: { x: 0 } },
    Cos:            { cat: 'Math', desc: 'Cosine (radians)', ins: [P('x', 'float', 'Rad')], outs: [P('out', 'float', 'cos')], defaults: { x: 0 } },
    Min:            { cat: 'Math', desc: 'Smaller of A, B', ins: [P('a', 'float', 'A'), P('b', 'float', 'B')], outs: [P('out', 'float', 'Min')], defaults: { a: 1, b: 5 } },
    Max:            { cat: 'Math', desc: 'Larger of A, B', ins: [P('a', 'float', 'A'), P('b', 'float', 'B')], outs: [P('out', 'float', 'Max')], defaults: { a: 1, b: 5 } },
    Clamp:          { cat: 'Math', desc: 'Keep X between Min and Max', ins: [P('x', 'float', 'X'), P('min', 'float', 'Min'), P('max', 'float', 'Max')], outs: [P('out', 'float', 'Out')], defaults: { x: 5, min: 0, max: 10 } },
    Lerp:           { cat: 'Math', desc: 'Smooth blend A → B by T', ins: [P('a', 'float', 'A'), P('b', 'float', 'B'), P('t', 'float', 'T')], outs: [P('out', 'float', 'Out')], defaults: { a: 0, b: 10, t: 0.5 } },
    MapRange:       { cat: 'Math', desc: 'Remap value between ranges', ins: [P('v', 'float', 'Val'), P('inMin', 'float', 'InMin'), P('inMax', 'float', 'InMax'), P('outMin', 'float', 'OutMin'), P('outMax', 'float', 'OutMax')], outs: [P('out', 'float', 'Out')], defaults: { v: 0.5, inMin: 0, inMax: 1, outMin: 0, outMax: 100 } },
    Random:         { cat: 'Math', desc: 'Random number in [Min, Max]', ins: [P('min', 'float', 'Min'), P('max', 'float', 'Max')], outs: [P('out', 'float', 'Rand')], defaults: { min: 0, max: 1 } },
    Round:          { cat: 'Math', desc: 'Round to nearest integer', ins: [P('x', 'float', 'X')], outs: [P('out', 'int', 'Int')], defaults: { x: 2.6 } },
    Compare:        { cat: 'Math', desc: 'Check A > B', ins: [P('a', 'float', 'A'), P('b', 'float', 'B')], outs: [P('out', 'bool', 'A > B')], defaults: { a: 5, b: 2 } },
    Equal:          { cat: 'Math', desc: 'Check A == B', ins: [P('a', 'float', 'A'), P('b', 'float', 'B')], outs: [P('out', 'bool', 'A == B')], defaults: { a: 1, b: 1 } },
    NotEqual:       { cat: 'Math', desc: 'Check A != B', ins: [P('a', 'float', 'A'), P('b', 'float', 'B')], outs: [P('out', 'bool', 'A != B')], defaults: { a: 1, b: 2 } },

    // ---- Vector ----
    MakeVec3:       { cat: 'Vector', desc: 'Build Vec3 from X, Y, Z', ins: [P('x', 'float', 'X'), P('y', 'float', 'Y'), P('z', 'float', 'Z')], outs: [P('vec', 'vec3', 'Vec3')], defaults: { x: 0, y: 1, z: 0 } },
    BreakVec3:      { cat: 'Vector', desc: 'Split Vec3 into X, Y, Z', ins: [P('vec', 'vec3', 'Vec3')], outs: [P('x', 'float', 'X'), P('y', 'float', 'Y'), P('z', 'float', 'Z')], defaults: { x: 0, y: 0, z: 0 } },
    AddVec3:        { cat: 'Vector', desc: 'Add two Vec3 values', ins: [P('a', 'vec3', 'A'), P('b', 'vec3', 'B')], outs: [P('out', 'vec3', 'A+B')], defaults: { a: [0, 0, 0], b: [0, 1, 0] } },
    ScaleVec3:      { cat: 'Vector', desc: 'Multiply Vec3 by scalar', ins: [P('vec', 'vec3', 'Vec3'), P('s', 'float', 'Scale')], outs: [P('out', 'vec3', 'Out')], defaults: { vec: [0, 1, 0], s: 2 } },
    Vec3Length:     { cat: 'Vector', desc: 'Length of Vec3', ins: [P('vec', 'vec3', 'Vec3')], outs: [P('len', 'float', 'Len')], defaults: { vec: [3, 4, 0] } },
    Vec3Distance:   { cat: 'Vector', desc: 'Distance between A and B', ins: [P('a', 'vec3', 'A'), P('b', 'vec3', 'B')], outs: [P('dist', 'float', 'Dist')], defaults: { a: [0, 0, 0], b: [1, 0, 0] } },
    Vec3Normalize:  { cat: 'Vector', desc: 'Unit-length direction', ins: [P('vec', 'vec3', 'Vec3')], outs: [P('out', 'vec3', 'Unit')], defaults: { vec: [0, 2, 0] } },
    LerpVec3:       { cat: 'Vector', desc: 'Blend Vec3 A → B by T', ins: [P('a', 'vec3', 'A'), P('b', 'vec3', 'B'), P('t', 'float', 'T')], outs: [P('out', 'vec3', 'Out')], defaults: { a: [0, 0, 0], b: [0, 5, 0], t: 0.5 } },

    // ---- String ----
    String:         { cat: 'String', desc: 'Constant text', ins: [], outs: [P('text', 'string', 'Text')], defaults: { text: 'Hello' } },
    Concat:         { cat: 'String', desc: 'Join A + B text', ins: [P('a', 'string', 'A'), P('b', 'string', 'B')], outs: [P('out', 'string', 'Text')], defaults: { a: 'Score: ', b: '10' } },
    Contains:       { cat: 'String', desc: 'Text contains substring', ins: [P('text', 'string', 'Text'), P('sub', 'string', 'Find')], outs: [P('out', 'bool', 'Has')], defaults: { text: 'hello', sub: 'ell' } },
    Length:         { cat: 'String', desc: 'Text character count', ins: [P('text', 'string', 'Text')], outs: [P('len', 'int', 'Len')], defaults: { text: 'hello' } },
    Upper:          { cat: 'String', desc: 'UPPERCASE text', ins: [P('text', 'string', 'Text')], outs: [P('out', 'string', 'Out')], defaults: { text: 'fm' } },
    Lower:          { cat: 'String', desc: 'lowercase text', ins: [P('text', 'string', 'Text')], outs: [P('out', 'string', 'Out')], defaults: { text: 'FM' } },

    // ---- Logic ----
    Bool:           { cat: 'Logic', desc: 'True / False constant', ins: [], outs: [P('value', 'bool', 'Value')], defaults: { value: 'true' } },
    And:            { cat: 'Logic', desc: 'Both A and B true', ins: [P('a', 'bool', 'A'), P('b', 'bool', 'B')], outs: [P('out', 'bool', 'A&&B')], defaults: {} },
    Or:             { cat: 'Logic', desc: 'Either A or B true', ins: [P('a', 'bool', 'A'), P('b', 'bool', 'B')], outs: [P('out', 'bool', 'A||B')], defaults: {} },
    Not:            { cat: 'Logic', desc: 'Invert bool', ins: [P('a', 'bool', 'A')], outs: [P('out', 'bool', '!A')], defaults: {} },
    Select:         { cat: 'Logic', desc: 'Pick A if true, else B', ins: [P('cond', 'bool', 'If'), P('a', 'any', 'True'), P('b', 'any', 'False')], outs: [P('out', 'any', 'Out')], defaults: {} },

    // ---- Variables ----
    GetVar:         { cat: 'Variables', desc: 'Read a graph variable', ins: [], outs: [P('value', 'any', 'Value')], defaults: { name: 'score' } },
    SetVar:         { cat: 'Variables', desc: 'Save value to graph variable', ins: [E('exec', 'In'), P('value', 'any', 'Value')], outs: [E('exec', 'Out')], defaults: { name: 'score', value: 0 } },
    IncrementVar:   { cat: 'Variables', desc: 'Add Amount to variable', ins: [E('exec', 'In'), P('amount', 'float', 'Amount')], outs: [E('exec', 'Out'), P('value', 'float', 'New Val')], defaults: { name: 'score', amount: 1 } },

    // ---- Audio, UI & Animation ----
    PlaySound:      { cat: 'Audio & UI', desc: 'Play an audio clip cue', ins: [E('exec', 'In'), P('clip', 'string', 'Clip')], outs: [E('exec', 'Out')], defaults: { clip: 'jump.wav' } },
    SetUIText:      { cat: 'Audio & UI', desc: 'Update Label/Button text', ins: [E('exec', 'In'), P('text', 'string', 'Text')], outs: [E('exec', 'Out')], defaults: { text: 'Score: 10' } },
    SetUIValue:     { cat: 'Audio & UI', desc: 'Update Slider/ProgressBar', ins: [E('exec', 'In'), P('value', 'float', 'Value')], outs: [E('exec', 'Out')], defaults: { value: 0.75 } },
    PlayAnimation:  { cat: 'Audio & UI', desc: 'Play an AnimationPlayer clip', ins: [E('exec', 'In'), P('clip', 'string', 'Clip')], outs: [E('exec', 'Out')], defaults: { clip: 'IdleBounce' } },
    ShakeCamera:    { cat: 'Audio & UI', desc: 'Trigger camera shake', ins: [E('exec', 'In'), P('intensity', 'float', 'Power')], outs: [E('exec', 'Out')], defaults: { intensity: 0.5 } },
    SpawnParticles: { cat: 'Audio & UI', desc: 'Burst particle effect', ins: [E('exec', 'In'), P('effect', 'string', 'FX')], outs: [E('exec', 'Out')], defaults: { effect: 'spark' } },

    // ---- Debug ----
    Print:          { cat: 'Debug', desc: 'Log text to Output', ins: [E('exec', 'In'), P('text', 'string', 'Text')], outs: [E('exec', 'Out')], defaults: { text: 'Hello from FM Flow' } },
    Assert:         { cat: 'Debug', desc: 'Warn if condition fails', ins: [E('exec', 'In'), P('cond', 'bool', 'Check'), P('msg', 'string', 'Message')], outs: [E('exec', 'Out')], defaults: { msg: 'Check failed!' } },
    Comment:        { cat: 'Debug', desc: 'Readable note on canvas', ins: [], outs: [], defaults: { note: 'Explain your logic here…' } },
  };

  const PRESETS = {
    'Default': () => ({
      name: 'MainFlow',
      variables: { score: 0 },
      nodes: [
        { id: 1, type: 'OnReady', title: 'OnReady', x: 32, y: 60, params: {} },
        { id: 2, type: 'Print', title: 'Print', x: 250, y: 60, params: { text: 'FM Flow ready!' } },
      ],
      edges: [{ fromNode: 1, fromPin: 'exec', toNode: 2, toPin: 'exec' }],
    }),
    'Player Jump': () => ({
      name: 'PlayerJump',
      variables: { score: 0, jumps: 0 },
      nodes: [
        { id: 1, type: 'OnKeyPressed', title: 'Key: space', x: 32, y: 70, params: { key: 'space' } },
        { id: 2, type: 'Jump', title: 'Jump', x: 250, y: 70, params: { force: 9 } },
        { id: 3, type: 'IncrementVar', title: 'jumps += 1', x: 470, y: 70, params: { name: 'jumps', amount: 1 } },
        { id: 4, type: 'PlaySound', title: 'PlaySound', x: 690, y: 70, params: { clip: 'jump.wav' } },
      ],
      edges: [
        { fromNode: 1, fromPin: 'exec', toNode: 2, toPin: 'exec' },
        { fromNode: 2, fromPin: 'exec', toNode: 3, toPin: 'exec' },
        { fromNode: 3, fromPin: 'exec', toNode: 4, toPin: 'exec' },
      ],
    }),
    'Timer Pulse': () => ({
      name: 'TimerPulse',
      variables: { count: 0 },
      nodes: [
        { id: 1, type: 'OnTimer', title: 'Timer', x: 30, y: 70, params: { timer: 'Timer' } },
        { id: 2, type: 'IncrementVar', title: 'count += 1', x: 240, y: 70, params: { name: 'count', amount: 1 } },
        { id: 3, type: 'SetColor', title: 'SetColor', x: 460, y: 70, params: { color: 'gold' } },
        { id: 4, type: 'Print', title: 'Print', x: 680, y: 70, params: { text: 'Pulse fired!' } },
      ],
      edges: [
        { fromNode: 1, fromPin: 'exec', toNode: 2, toPin: 'exec' },
        { fromNode: 2, fromPin: 'exec', toNode: 3, toPin: 'exec' },
        { fromNode: 3, fromPin: 'exec', toNode: 4, toPin: 'exec' },
      ],
    }),
    'Patrol AI': () => ({
      name: 'PatrolAI',
      variables: { speed: 2 },
      nodes: [
        { id: 1, type: 'OnUpdate', title: 'OnUpdate', x: 30, y: 80, params: {} },
        { id: 2, type: 'RotateBy', title: 'RotateBy', x: 250, y: 80, params: { delta: [0, 30, 0] } },
        { id: 3, type: 'MoveBy', title: 'MoveBy', x: 470, y: 80, params: { offset: [0, 0, 0.2] } },
      ],
      edges: [
        { fromNode: 1, fromPin: 'exec', toNode: 2, toPin: 'exec' },
        { fromNode: 2, fromPin: 'exec', toNode: 3, toPin: 'exec' },
      ],
    }),
    'Empty': () => ({ name: 'EmptyFlow', variables: {}, nodes: [], edges: [] }),
  };

  function isEventNode(type) {
    return ['Event', 'OnReady', 'OnUpdate', 'OnKeyPressed', 'OnTimer', 'OnCollision', 'OnClicked', 'CustomEvent'].includes(type);
  }

  function createFlowEditor(container, { onLog, onSaveFile, onLoadFile, onRunNode, onExportScript } = {}) {
    let graph = PRESETS.Default();
    let nextId = 3;
    let pan = { x: 16, y: 16 };
    let zoom = 1.0;
    let selectedId = 0;
    let wireDrag = null;
    let activePath = 'res://main.flow';
    let undoStack = [];
    let redoStack = [];
    let pulseIds = new Set();
    let doOnceFired = new Set();
    let flipStates = new Map();
    let gateOpen = new Map();
    let paletteOpen = false;
    let varsOpen = false;
    let pointers = new Map();
    let pinchStart = null;

    container.replaceChildren();
    // CRITICAL: Never set inline display:flex — [hidden] { display: none !important } must hide #flowws!
    container.style.flexDirection = 'column';
    container.style.background = '#141820';
    container.style.position = 'relative';
    container.style.overflow = 'hidden';

    // ---- Toolbar ----
    const bar = document.createElement('div');
    bar.className = 'toolrow';
    bar.style.cssText = 'flex-wrap:wrap;gap:4px;padding:4px 6px;flex-shrink:0;background:#1c212b;border-bottom:1px solid #2d3442;';

    const btnPalette = mkBtn('＋ Node', () => togglePalette(), 'primary');
    const btnVars = mkBtn('𝑥 Vars', () => toggleVars());
    const btnDel = mkBtn('🗑', () => deleteSelected());
    btnDel.title = 'Delete selected node';
    btnDel.disabled = true;
    const btnUndo = mkBtn('↶', () => undo());
    btnUndo.title = 'Undo';
    const btnRedo = mkBtn('↷', () => redo());
    btnRedo.title = 'Redo';

    const presetSel = document.createElement('select');
    presetSel.style.cssText = 'padding:2px 4px;font-size:11px;background:#242b38;color:#dbe4f3;border:1px solid #394356;border-radius:4px;';
    const ph = document.createElement('option');
    ph.value = ''; ph.textContent = 'Presets…';
    presetSel.append(ph);
    Object.keys(PRESETS).forEach((k) => {
      const o = document.createElement('option'); o.value = k; o.textContent = k; presetSel.append(o);
    });
    presetSel.addEventListener('change', () => {
      if (!presetSel.value) return;
      pushUndo();
      load(PRESETS[presetSel.value]());
      log('info', 'Loaded preset: ' + presetSel.value);
      presetSel.value = '';
    });

    const btnVal = mkBtn('✓ Check', () => validateFlow());
    const btnRun = mkBtn('▶ Run', () => runFlow(), 'primary');
    const btnToScript = mkBtn('→ FM Script', () => {
      const code = generateScript();
      if (onExportScript) onExportScript(code);
      else log('info', 'Generated FM Script:\n' + code);
    });
    btnToScript.title = 'Convert visual flow into readable English FM Script';
    const btnReset = mkBtn('⌖ Reset', () => { pan = { x: 16, y: 16 }; zoom = 1; render(); });
    const btnSave = mkBtn('Save', () => {
      if (onSaveFile) onSaveFile(activePath, JSON.stringify(graph, null, 2));
      log('info', 'Saved ' + activePath);
    });
    const btnLoad = mkBtn('Reload', () => {
      if (onLoadFile) {
        const raw = onLoadFile(activePath);
        if (raw) { try { load(JSON.parse(raw)); log('info', 'Loaded ' + activePath); } catch (e) { log('error', e.message); } }
        else log('warning', 'No saved file yet at ' + activePath);
      }
    });
    const zoomLbl = document.createElement('span');
    zoomLbl.className = 'dim mono';
    zoomLbl.style.cssText = 'font-size:11px;margin-left:auto;';
    zoomLbl.textContent = '100%';
    bar.append(btnPalette, btnVars, btnDel, btnUndo, btnRedo, presetSel, btnVal, btnRun, btnToScript, btnReset, btnSave, btnLoad, zoomLbl);

    // ---- Stage + overlays ----
    const bodyWrap = document.createElement('div');
    bodyWrap.style.cssText = 'flex:1;position:relative;overflow:hidden;min-height:120px;display:flex;';

    const varsDrawer = document.createElement('div');
    varsDrawer.style.cssText = 'width:185px;background:#1a1f28;border-right:1px solid #2e3645;padding:6px;display:none;flex-direction:column;gap:6px;overflow:auto;flex-shrink:0;';

    const stage = document.createElement('div');
    stage.style.cssText = 'flex:1;position:relative;overflow:hidden;min-height:120px;touch-action:none;background-image:radial-gradient(#2c3544 1px,transparent 1px);background-size:24px 24px;cursor:grab;';
    const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
    svg.style.cssText = 'position:absolute;inset:0;width:100%;height:100%;overflow:visible;pointer-events:none;';
    const layer = document.createElement('div');
    layer.style.cssText = 'position:absolute;inset:0;transform-origin:0 0;';

    // Quick-add searchable palette overlay
    const palette = document.createElement('div');
    palette.style.cssText = 'position:absolute;top:10px;left:10px;width:min(320px,calc(100% - 20px));max-height:70%;background:#1e2430f5;border:1px solid #48546b;border-radius:8px;box-shadow:0 12px 32px #000b;display:none;flex-direction:column;z-index:20;overflow:hidden;';
    const palSearch = document.createElement('input');
    palSearch.placeholder = 'Search 70+ Flow nodes (jump, branch, add, color…)';
    palSearch.style.cssText = 'margin:8px;padding:6px 8px;border-radius:5px;border:1px solid #3c465a;background:#141820;color:#eef3fc;font-size:12px;';
    const palList = document.createElement('div');
    palList.style.cssText = 'flex:1;overflow:auto;padding:0 6px 8px;display:flex;flex-direction:column;gap:2px;';
    palette.append(palSearch, palList);
    palSearch.addEventListener('input', () => renderPalette());

    stage.append(svg, layer, palette);
    bodyWrap.append(varsDrawer, stage);
    container.append(bar, bodyWrap);

    function mkBtn(text, onClick, cls) {
      const b = document.createElement('button');
      b.textContent = text;
      b.style.cssText = 'font-size:11px;padding:3px 7px;';
      if (cls) b.className = cls;
      b.addEventListener('click', onClick);
      return b;
    }
    function log(level, msg) { if (onLog) onLog(level, msg); }
    function pushUndo() {
      undoStack.push(JSON.stringify(graph));
      if (undoStack.length > 40) undoStack.shift();
      redoStack = [];
    }
    function undo() {
      if (!undoStack.length) return;
      redoStack.push(JSON.stringify(graph));
      graph = JSON.parse(undoStack.pop());
      selectedId = 0;
      render();
    }
    function redo() {
      if (!redoStack.length) return;
      undoStack.push(JSON.stringify(graph));
      graph = JSON.parse(redoStack.pop());
      selectedId = 0;
      render();
    }

    function togglePalette(force) {
      paletteOpen = force !== undefined ? force : !paletteOpen;
      palette.style.display = paletteOpen ? 'flex' : 'none';
      if (paletteOpen) { renderPalette(); palSearch.focus({ preventScroll: true }); }
    }
    function toggleVars(force) {
      varsOpen = force !== undefined ? force : !varsOpen;
      varsDrawer.style.display = varsOpen ? 'flex' : 'none';
      if (varsOpen) renderVarsDrawer();
    }

    function renderPalette() {
      const q = palSearch.value.trim().toLowerCase();
      palList.replaceChildren();
      const entries = Object.entries(NODE_DEFS).filter(([type, d]) =>
        !q || type.toLowerCase().includes(q) || d.cat.toLowerCase().includes(q) || (d.desc || '').toLowerCase().includes(q)
      );
      if (!entries.length) {
        const empty = document.createElement('div');
        empty.textContent = 'No matching nodes';
        empty.style.cssText = 'padding:8px;font-size:11px;color:#8893a5;';
        palList.append(empty);
        return;
      }
      for (const [type, d] of entries) {
        const row = document.createElement('button');
        row.style.cssText = 'display:flex;flex-direction:column;align-items:flex-start;gap:1px;padding:5px 7px;text-align:left;background:#242b38;border:1px solid #30394a;border-radius:5px;cursor:pointer;color:#edf2fa;';
        const top = document.createElement('div');
        top.style.cssText = 'display:flex;width:100%;justify-content:space-between;align-items:center;font-size:12px;font-weight:600;';
        const nm = document.createElement('span'); nm.textContent = type;
        const ct = document.createElement('span'); ct.textContent = d.cat;
        ct.style.cssText = `font-size:10px;padding:1px 5px;border-radius:4px;background:${CAT_COLOR[d.cat] || '#3a4252'};color:#fff;`;
        top.append(nm, ct);
        const ds = document.createElement('div');
        ds.textContent = d.desc || '';
        ds.style.cssText = 'font-size:10px;color:#93a0b4;';
        row.append(top, ds);
        row.addEventListener('click', () => { addNode(type); togglePalette(false); });
        palList.append(row);
      }
    }

    function renderVarsDrawer() {
      if (!graph.variables) graph.variables = {};
      varsDrawer.replaceChildren();
      const hdr = document.createElement('div');
      hdr.style.cssText = 'display:flex;justify-content:space-between;align-items:center;font-size:11px;font-weight:700;color:#d6e0f0;';
      hdr.textContent = 'Graph Variables';
      varsDrawer.append(hdr);

      const addRow = document.createElement('div');
      addRow.style.cssText = 'display:flex;gap:3px;';
      const ni = document.createElement('input');
      ni.placeholder = 'name';
      ni.style.cssText = 'flex:1;min-width:0;font-size:11px;padding:2px 4px;';
      const addB = mkBtn('＋', () => {
        const k = ni.value.trim().replace(/[^A-Za-z0-9_]/g, '');
        if (!k) return;
        pushUndo();
        graph.variables[k] = 0;
        ni.value = '';
        renderVarsDrawer();
      });
      addRow.append(ni, addB);
      varsDrawer.append(addRow);

      for (const k of Object.keys(graph.variables)) {
        const card = document.createElement('div');
        card.style.cssText = 'background:#232a36;border:1px solid #353f52;border-radius:5px;padding:5px;display:flex;flex-direction:column;gap:4px;';
        const r1 = document.createElement('div');
        r1.style.cssText = 'display:flex;justify-content:space-between;align-items:center;font-size:11px;font-weight:600;';
        const lbl = document.createElement('span'); lbl.textContent = k;
        const rm = mkBtn('×', () => { pushUndo(); delete graph.variables[k]; renderVarsDrawer(); });
        rm.style.cssText = 'padding:0 4px;font-size:11px;';
        r1.append(lbl, rm);
        const vi = document.createElement('input');
        vi.value = String(graph.variables[k]);
        vi.style.cssText = 'font-size:11px;padding:2px 4px;';
        vi.addEventListener('change', () => {
          const v = vi.value.trim();
          graph.variables[k] = v === 'true' ? true : v === 'false' ? false : (!isNaN(Number(v)) && v !== '' ? Number(v) : v);
        });
        const r2 = document.createElement('div');
        r2.style.cssText = 'display:flex;gap:3px;';
        r2.append(
          mkBtn('Get', () => addNode('GetVar', { name: k })),
          mkBtn('Set', () => addNode('SetVar', { name: k, value: graph.variables[k] }))
        );
        card.append(r1, vi, r2);
        varsDrawer.append(card);
      }
    }

    function updateToolbar() {
      btnDel.disabled = !selectedId;
      btnUndo.disabled = !undoStack.length;
      btnRedo.disabled = !redoStack.length;
      zoomLbl.textContent = Math.round(zoom * 100) + '%';
    }

    function addNode(type, customParams) {
      const def = NODE_DEFS[type];
      if (!def) return null;
      pushUndo();
      const n = {
        id: nextId++,
        type,
        title: type,
        x: Math.round((80 - pan.x) / zoom + (graph.nodes.length % 5) * 34),
        y: Math.round((70 - pan.y) / zoom + (graph.nodes.length % 5) * 30),
        params: Object.assign(JSON.parse(JSON.stringify(def.defaults || {})), customParams || {}),
      };
      graph.nodes.push(n);
      selectedId = n.id;
      render();
      return n;
    }

    function deleteNodeById(id) {
      if (!id) return;
      pushUndo();
      graph.nodes = graph.nodes.filter((n) => n.id !== id);
      graph.edges = graph.edges.filter((e) => e.fromNode !== id && e.toNode !== id);
      if (selectedId === id) selectedId = 0;
      render();
    }
    function deleteSelected() { deleteNodeById(selectedId); }

    function pinPos(nodeId, side, pinId) {
      const el = layer.querySelector(`[data-pin="${nodeId}:${side}:${pinId}"]`);
      if (!el) return null;
      const sr = stage.getBoundingClientRect();
      if (sr.width <= 0 || sr.height <= 0) return null;
      const pr = el.getBoundingClientRect();
      return { x: pr.left - sr.left + pr.width / 2, y: pr.top - sr.top + pr.height / 2 };
    }
    function bezier(x1, y1, x2, y2) {
      const dx = Math.max(44, Math.abs(x2 - x1) * 0.5);
      return `M ${x1} ${y1} C ${x1 + dx} ${y1}, ${x2 - dx} ${y2}, ${x2} ${y2}`;
    }

    function renderWires() {
      svg.replaceChildren();
      if (container.hidden) return;
      const sr = stage.getBoundingClientRect();
      if (sr.width <= 0 || sr.height <= 0) return;
      for (const e of graph.edges) {
        const a = pinPos(e.fromNode, 'out', e.fromPin);
        const b = pinPos(e.toNode, 'in', e.toPin);
        if (!a || !b) continue;
        const fromNode = graph.nodes.find((n) => n.id === e.fromNode);
        const def = fromNode && NODE_DEFS[fromNode.type];
        const pinDef = def && def.outs.find((p) => p.id === e.fromPin);
        const color = PIN_COLOR[pinDef ? pinDef.type : 'exec'] || '#aaa';
        const d = bezier(a.x, a.y, b.x, b.y);
        const path = document.createElementNS('http://www.w3.org/2000/svg', 'path');
        path.setAttribute('d', d);
        path.setAttribute('fill', 'none');
        path.setAttribute('stroke', color);
        path.setAttribute('stroke-width', pinDef && pinDef.type === 'exec' ? '2.6' : '2');
        path.setAttribute('stroke-linecap', 'round');
        svg.append(path);
        // Invisible wide hit target for double-click disconnect
        const hit = document.createElementNS('http://www.w3.org/2000/svg', 'path');
        hit.setAttribute('d', d);
        hit.setAttribute('fill', 'none');
        hit.setAttribute('stroke', 'transparent');
        hit.setAttribute('stroke-width', '14');
        hit.style.pointerEvents = 'stroke';
        hit.style.cursor = 'pointer';
        hit.title = 'Double-click wire to disconnect';
        hit.addEventListener('dblclick', (ev) => {
          ev.stopPropagation();
          pushUndo();
          graph.edges = graph.edges.filter((x) => x !== e);
          renderWires();
        });
        svg.append(hit);
      }
      if (wireDrag) {
        const path = document.createElementNS('http://www.w3.org/2000/svg', 'path');
        path.setAttribute('d', bezier(wireDrag.x1, wireDrag.y1, wireDrag.x2, wireDrag.y2));
        path.setAttribute('fill', 'none');
        path.setAttribute('stroke', PIN_COLOR[wireDrag.type] || '#6fb0e8');
        path.setAttribute('stroke-width', '2.2');
        path.setAttribute('stroke-dasharray', '5 4');
        svg.append(path);
      }
    }

    function render() {
      updateToolbar();
      layer.style.transform = `translate(${pan.x}px, ${pan.y}px) scale(${zoom})`;
      layer.replaceChildren();
      const gs = Math.max(12, Math.round(24 * zoom));
      stage.style.backgroundSize = `${gs}px ${gs}px`;
      stage.style.backgroundPosition = `${pan.x}px ${pan.y}px`;

      for (const n of graph.nodes) {
        const def = NODE_DEFS[n.type] || NODE_DEFS.Print;
        const hdrCol = CAT_COLOR[def.cat] || '#3b4352';
        const pulsing = pulseIds.has(n.id);
        const card = document.createElement('div');
        card.style.cssText =
          `position:absolute;left:${n.x}px;top:${n.y}px;min-width:170px;background:#202631;border:1.5px solid ${pulsing ? '#4ade80' : (n.id === selectedId ? '#6fb0e8' : '#3a4354')};border-radius:7px;box-shadow:${pulsing ? '0 0 18px #4ade8088' : '0 6px 18px #0007'};user-select:none;touch-action:none;`;
        card.addEventListener('pointerdown', (e) => {
          if (e.target.dataset.pin || e.target.tagName === 'INPUT' || e.target.tagName === 'BUTTON') return;
          e.stopPropagation();
          selectedId = n.id;
          updateToolbar();
          const sx = e.clientX, sy = e.clientY, ox = n.x, oy = n.y;
          let moved = false;
          const move = (ev) => {
            moved = true;
            n.x = Math.round(ox + (ev.clientX - sx) / zoom);
            n.y = Math.round(oy + (ev.clientY - sy) / zoom);
            card.style.left = n.x + 'px';
            card.style.top = n.y + 'px';
            renderWires();
          };
          const up = () => {
            window.removeEventListener('pointermove', move);
            window.removeEventListener('pointerup', up);
            window.removeEventListener('pointercancel', up);
            if (moved) render();
          };
          window.addEventListener('pointermove', move);
          window.addEventListener('pointerup', up);
          window.addEventListener('pointercancel', up);
        });

        const hdr = document.createElement('div');
        hdr.style.cssText = `padding:4px 6px 4px 8px;background:${hdrCol};border-radius:5px 5px 0 0;font-weight:600;font-size:12px;color:#fff;cursor:move;display:flex;justify-content:space-between;align-items:center;gap:6px;`;
        const ttl = document.createElement('span');
        ttl.textContent = n.title || n.type;
        const xBtn = document.createElement('button');
        xBtn.textContent = '×';
        xBtn.title = 'Delete flow node';
        xBtn.style.cssText = 'padding:0 5px;min-width:0;min-height:0;line-height:16px;font-size:13px;background:#0004;border:none;border-radius:3px;color:#fff;cursor:pointer;';
        xBtn.addEventListener('click', (e) => { e.stopPropagation(); deleteNodeById(n.id); });
        hdr.append(ttl, xBtn);
        card.append(hdr);

        const body = document.createElement('div');
        body.style.cssText = 'padding:6px 8px;display:flex;justify-content:space-between;gap:14px;';
        const insCol = document.createElement('div');
        insCol.style.cssText = 'display:flex;flex-direction:column;gap:5px;';
        for (const p of def.ins) insCol.append(makePinRow(n, 'in', p));
        const outsCol = document.createElement('div');
        outsCol.style.cssText = 'display:flex;flex-direction:column;gap:5px;align-items:flex-end;';
        for (const p of def.outs) outsCol.append(makePinRow(n, 'out', p));
        body.append(insCol, outsCol);
        card.append(body);

        if (n.params && Object.keys(n.params).length) {
          const pf = document.createElement('div');
          pf.style.cssText = 'padding:0 8px 6px;display:flex;flex-direction:column;gap:3px;';
          for (const k of Object.keys(n.params)) {
            const row = document.createElement('div');
            row.style.cssText = 'display:flex;align-items:center;gap:4px;font-size:11px;color:#93a0b4;';
            const lbl = document.createElement('span');
            lbl.textContent = k;
            lbl.style.minWidth = '34px';
            const inp = document.createElement('input');
            inp.value = Array.isArray(n.params[k]) ? n.params[k].join(', ') : String(n.params[k]);
            inp.style.cssText = 'flex:1;min-width:0;font-size:11px;padding:1px 4px;background:#151922;border:1px solid #353f52;border-radius:3px;color:#e6edf8;';
            inp.addEventListener('change', () => {
              const v = inp.value;
              if (Array.isArray(n.params[k])) {
                const nums = v.split(/[,\s]+/).filter(Boolean).map(Number);
                if (nums.length >= 3 && nums.every(Number.isFinite)) n.params[k] = nums.slice(0, 3);
              } else {
                n.params[k] = typeof n.params[k] === 'number' ? (Number(v) || 0) : v;
              }
            });
            row.append(lbl, inp);
            pf.append(row);
          }
          card.append(pf);
        }
        layer.append(card);
      }
      requestAnimationFrame(renderWires);
    }

    function makePinRow(node, side, p) {
      const row = document.createElement('div');
      row.style.cssText = 'display:flex;align-items:center;gap:5px;font-size:11px;';
      const dot = document.createElement('span');
      dot.dataset.pin = `${node.id}:${side}:${p.id}`;
      const col = PIN_COLOR[p.type] || '#ccc';
      dot.style.cssText =
        `width:12px;height:12px;display:inline-block;cursor:crosshair;touch-action:none;background:${col};border:1px solid #0008;border-radius:${p.type === 'exec' ? '2px' : '50%'};`;
      dot.title = `${p.label} (${p.type})`;

      dot.addEventListener('pointerdown', (e) => {
        e.stopPropagation();
        const sr = stage.getBoundingClientRect();
        const pr = dot.getBoundingClientRect();
        wireDrag = {
          nodeId: node.id, side, pinId: p.id, type: p.type,
          x1: pr.left - sr.left + pr.width / 2, y1: pr.top - sr.top + pr.height / 2,
          x2: pr.left - sr.left + pr.width / 2, y2: pr.top - sr.top + pr.height / 2,
        };
        const move = (ev) => {
          const curSr = stage.getBoundingClientRect();
          wireDrag.x2 = ev.clientX - curSr.left;
          wireDrag.y2 = ev.clientY - curSr.top;
          renderWires();
        };
        const up = (ev) => {
          window.removeEventListener('pointermove', move);
          window.removeEventListener('pointerup', up);
          window.removeEventListener('pointercancel', up);
          const target = ev.type === 'pointerup' && document.elementFromPoint
            ? document.elementFromPoint(ev.clientX, ev.clientY)
            : null;
          if (target && target.dataset && target.dataset.pin) {
            const [tid, tside, tpin] = target.dataset.pin.split(':');
            if (tside !== side && Number(tid) !== node.id) {
              pushUndo();
              const fromNode = side === 'out' ? node.id : Number(tid);
              const fromPin = side === 'out' ? p.id : tpin;
              const toNode = side === 'out' ? Number(tid) : node.id;
              const toPin = side === 'out' ? tpin : p.id;
              graph.edges = graph.edges.filter((ed) => !(ed.toNode === toNode && ed.toPin === toPin));
              graph.edges.push({ fromNode, fromPin, toNode, toPin });
            }
          }
          wireDrag = null;
          renderWires();
        };
        window.addEventListener('pointermove', move);
        window.addEventListener('pointerup', up);
        window.addEventListener('pointercancel', up);
      });

      const lbl = document.createElement('span');
      lbl.textContent = p.label;
      if (side === 'in') row.append(dot, lbl);
      else row.append(lbl, dot);
      return row;
    }

    // ---- Wheel zoom + Multi-touch pinch zoom + Pan + double-click palette ----
    stage.addEventListener('dblclick', (e) => {
      if (e.target === stage || e.target === layer || e.target === svg) togglePalette(true);
    });
    stage.addEventListener('wheel', (e) => {
      e.preventDefault();
      const sr = stage.getBoundingClientRect();
      const mx = e.clientX - sr.left, my = e.clientY - sr.top;
      const factor = e.deltaY < 0 ? 1.12 : 1 / 1.12;
      const next = Math.max(0.35, Math.min(2.4, zoom * factor));
      pan.x = mx - (mx - pan.x) * (next / zoom);
      pan.y = my - (my - pan.y) * (next / zoom);
      zoom = next;
      render();
    }, { passive: false });

    stage.addEventListener('pointerdown', (e) => {
      if (e.target !== stage && e.target !== layer && e.target !== svg) return;
      pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
      if (pointers.size === 2) {
        const pts = [...pointers.values()];
        pinchStart = {
          dist: Math.hypot(pts[1].x - pts[0].x, pts[1].y - pts[0].y) || 1,
          zoom,
          panX: pan.x,
          panY: pan.y,
        };
        return;
      }
      selectedId = 0;
      updateToolbar();
      const sx = e.clientX, sy = e.clientY, ox = pan.x, oy = pan.y;
      stage.style.cursor = 'grabbing';
      const move = (ev) => {
        if (pointers.has(ev.pointerId)) pointers.set(ev.pointerId, { x: ev.clientX, y: ev.clientY });
        if (pointers.size === 2 && pinchStart) {
          const pts = [...pointers.values()];
          const d = Math.hypot(pts[1].x - pts[0].x, pts[1].y - pts[0].y) || 1;
          zoom = Math.max(0.35, Math.min(2.4, pinchStart.zoom * (d / pinchStart.dist)));
          updateToolbar();
          layer.style.transform = `translate(${pan.x}px, ${pan.y}px) scale(${zoom})`;
          renderWires();
          return;
        }
        pan.x = ox + (ev.clientX - sx);
        pan.y = oy + (ev.clientY - sy);
        layer.style.transform = `translate(${pan.x}px, ${pan.y}px) scale(${zoom})`;
        renderWires();
      };
      const up = (ev) => {
        pointers.delete(ev.pointerId);
        if (pointers.size < 2) pinchStart = null;
        stage.style.cursor = 'grab';
        window.removeEventListener('pointermove', move);
        window.removeEventListener('pointerup', up);
        window.removeEventListener('pointercancel', up);
      };
      window.addEventListener('pointermove', move);
      window.addEventListener('pointerup', up);
      window.addEventListener('pointercancel', up);
    });

    if (typeof ResizeObserver !== 'undefined') {
      const ro = new ResizeObserver(() => {
        if (!container.hidden) requestAnimationFrame(renderWires);
      });
      ro.observe(stage);
    }

    function validateFlow() {
      const events = graph.nodes.filter((n) => isEventNode(n.type));
      if (!events.length) { log('warning', 'Flow has no Event entry node.'); return false; }
      log('info', `Flow valid: ${graph.nodes.length} nodes, ${graph.edges.length} wires, ${events.length} event(s), ${Object.keys(graph.variables || {}).length} var(s).`);
      return true;
    }

    function evalData(nodeId, outPin, seen = new Set()) {
      if (seen.has(nodeId)) return 0;
      seen.add(nodeId);
      const n = graph.nodes.find((x) => x.id === nodeId);
      if (!n) return 0;
      const incoming = (pinId) => {
        const edge = graph.edges.find((e) => e.toNode === nodeId && e.toPin === pinId);
        return edge ? evalData(edge.fromNode, edge.fromPin, new Set(seen)) : undefined;
      };
      const num = (pin, def) => Number(incoming(pin) ?? n.params[pin] ?? def) || 0;
      const str = (pin, def) => String(incoming(pin) ?? n.params[pin] ?? def);
      const vec = (pin, def) => {
        const v = incoming(pin) ?? n.params[pin] ?? def;
        return Array.isArray(v) ? [Number(v[0]) || 0, Number(v[1]) || 0, Number(v[2]) || 0] : [0, 0, 0];
      };
      const vars = graph.variables || {};
      switch (n.type) {
        case 'Number': return num('value', 0);
        case 'String': return str('text', '');
        case 'Bool': return String(n.params.value).toLowerCase() === 'true' || n.params.value === true;
        case 'GetVar': return vars[n.params.name] ?? 0;
        case 'Reroute': return incoming('in') ?? 0;
        case 'Add': return num('a', 0) + num('b', 0);
        case 'Subtract': return num('a', 0) - num('b', 0);
        case 'Multiply': return num('a', 1) * num('b', 1);
        case 'Divide': { const b = num('b', 1); return b === 0 ? 0 : num('a', 0) / b; }
        case 'Modulo': { const b = num('b', 1); return b === 0 ? 0 : num('a', 0) % b; }
        case 'Power': return Math.pow(num('a', 0), num('b', 1));
        case 'Abs': return Math.abs(num('x', 0));
        case 'Sqrt': return Math.sqrt(Math.max(0, num('x', 0)));
        case 'Sin': return Math.sin(num('x', 0));
        case 'Cos': return Math.cos(num('x', 0));
        case 'Min': return Math.min(num('a', 0), num('b', 0));
        case 'Max': return Math.max(num('a', 0), num('b', 0));
        case 'Clamp': return Math.max(num('min', 0), Math.min(num('max', 1), num('x', 0)));
        case 'Lerp': return num('a', 0) + (num('b', 1) - num('a', 0)) * num('t', 0.5);
        case 'MapRange': {
          const i0 = num('inMin', 0), i1 = num('inMax', 1), o0 = num('outMin', 0), o1 = num('outMax', 100);
          return i1 === i0 ? o0 : o0 + ((num('v', 0) - i0) / (i1 - i0)) * (o1 - o0);
        }
        case 'Random': { const lo = num('min', 0), hi = num('max', 1); return lo + Math.random() * (hi - lo); }
        case 'Round': return Math.round(num('x', 0));
        case 'Compare': return num('a', 0) > num('b', 0);
        case 'Equal': return num('a', 0) === num('b', 0);
        case 'NotEqual': return num('a', 0) !== num('b', 0);
        case 'MakeVec3': return [num('x', 0), num('y', 0), num('z', 0)];
        case 'BreakVec3': {
          const v = vec('vec', [n.params.x || 0, n.params.y || 0, n.params.z || 0]);
          return outPin === 'x' ? v[0] : outPin === 'y' ? v[1] : v[2];
        }
        case 'AddVec3': { const a = vec('a', [0, 0, 0]), b = vec('b', [0, 0, 0]); return [a[0] + b[0], a[1] + b[1], a[2] + b[2]]; }
        case 'ScaleVec3': { const v = vec('vec', [0, 0, 0]), s = num('s', 1); return [v[0] * s, v[1] * s, v[2] * s]; }
        case 'Vec3Length': { const v = vec('vec', [0, 0, 0]); return Math.hypot(v[0], v[1], v[2]); }
        case 'Vec3Distance': { const a = vec('a', [0, 0, 0]), b = vec('b', [0, 0, 0]); return Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]); }
        case 'Vec3Normalize': { const v = vec('vec', [0, 1, 0]); const l = Math.hypot(v[0], v[1], v[2]) || 1; return [v[0] / l, v[1] / l, v[2] / l]; }
        case 'LerpVec3': { const a = vec('a', [0, 0, 0]), b = vec('b', [0, 0, 0]), t = num('t', 0.5); return [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t]; }
        case 'Concat': return str('a', '') + str('b', '');
        case 'Contains': return str('text', '').includes(str('sub', ''));
        case 'Length': return str('text', '').length;
        case 'Upper': return str('text', '').toUpperCase();
        case 'Lower': return str('text', '').toLowerCase();
        case 'And': return !!incoming('a') && !!incoming('b');
        case 'Or': return !!incoming('a') || !!incoming('b');
        case 'Not': return !incoming('a');
        case 'Select': return incoming('cond') ? incoming('a') : incoming('b');
        case 'OnUpdate': return 0.016;
        case 'GetPosition': return (onRunNode && onRunNode('GetPosition', null)) || [0, 0, 0];
        default: return n.params[outPin];
      }
    }

    function flashPulse(ids) {
      pulseIds = new Set(ids);
      render();
      setTimeout(() => { pulseIds.clear(); if (!container.hidden) render(); }, 650);
    }

    function execFrom(nodeId, steps = 0, visited = []) {
      if (steps > 64) { log('warning', 'Flow step limit reached.'); return; }
      const n = graph.nodes.find((x) => x.id === nodeId);
      if (!n) return;
      visited.push(n.id);
      const nextEdge = (pin = 'exec') => graph.edges.find((e) => e.fromNode === nodeId && e.fromPin === pin);
      const valIn = (pin, fallback) => {
        const e = graph.edges.find((ed) => ed.toNode === nodeId && ed.toPin === pin);
        return e ? evalData(e.fromNode, e.fromPin) : fallback;
      };
      if (n.type === 'Print') {
        log('info', String(valIn('text', n.params.text || '')));
        const ne = nextEdge(); if (ne) execFrom(ne.toNode, steps + 1, visited);
      } else if (n.type === 'Assert') {
        if (!valIn('cond', false)) log('warning', 'Assert: ' + String(valIn('msg', n.params.msg || 'failed')));
        const ne = nextEdge(); if (ne) execFrom(ne.toNode, steps + 1, visited);
      } else if (n.type === 'Branch') {
        const cond = !!valIn('cond', true);
        const ne = nextEdge(cond ? 'true' : 'false'); if (ne) execFrom(ne.toNode, steps + 1, visited);
      } else if (n.type === 'Sequence') {
        ['then0', 'then1', 'then2'].forEach((p) => { const e = nextEdge(p); if (e) execFrom(e.toNode, steps + 1, visited); });
      } else if (n.type === 'RepeatN') {
        const k = Math.max(0, Math.min(32, Math.floor(Number(valIn('times', n.params.times)) || 0)));
        const eb = nextEdge('body');
        if (eb) for (let i = 0; i < k; i++) execFrom(eb.toNode, steps + 1, visited);
        const ed = nextEdge('done'); if (ed) execFrom(ed.toNode, steps + 1, visited);
      } else if (n.type === 'ForLoop') {
        const a = Math.floor(Number(valIn('from', n.params.from)) || 0);
        const b = Math.floor(Number(valIn('to', n.params.to)) || 0);
        const eb = nextEdge('body');
        if (eb) for (let i = a; i <= Math.min(b, a + 32); i++) execFrom(eb.toNode, steps + 1, visited);
        const ed = nextEdge('done'); if (ed) execFrom(ed.toNode, steps + 1, visited);
      } else if (n.type === 'DoOnce') {
        if (!doOnceFired.has(n.id)) {
          doOnceFired.add(n.id);
          const ne = nextEdge(); if (ne) execFrom(ne.toNode, steps + 1, visited);
        }
      } else if (n.type === 'FlipFlop') {
        const cur = !flipStates.get(n.id);
        flipStates.set(n.id, cur);
        const ne = nextEdge(cur ? 'a' : 'b'); if (ne) execFrom(ne.toNode, steps + 1, visited);
      } else if (n.type === 'Gate') {
        if (gateOpen.get(n.id) ?? (String(n.params.open) !== 'false')) {
          const ne = nextEdge(); if (ne) execFrom(ne.toNode, steps + 1, visited);
        }
      } else if (n.type === 'SwitchInt') {
        const v = Math.floor(Number(valIn('value', n.params.value)) || 0);
        const ne = nextEdge(v === 0 ? 'c0' : v === 1 ? 'c1' : 'def');
        if (ne) execFrom(ne.toNode, steps + 1, visited);
      } else if (n.type === 'SetVar') {
        if (!graph.variables) graph.variables = {};
        graph.variables[n.params.name] = valIn('value', n.params.value ?? 0);
        if (varsOpen) renderVarsDrawer();
        const ne = nextEdge(); if (ne) execFrom(ne.toNode, steps + 1, visited);
      } else if (n.type === 'IncrementVar') {
        if (!graph.variables) graph.variables = {};
        graph.variables[n.params.name] = (Number(graph.variables[n.params.name]) || 0) + (Number(valIn('amount', n.params.amount)) || 0);
        if (varsOpen) renderVarsDrawer();
        const ne = nextEdge(); if (ne) execFrom(ne.toNode, steps + 1, visited);
      } else if (n.type === 'Delay') {
        const sec = Math.max(0.05, Number(valIn('seconds', n.params.seconds)) || 0.5);
        log('info', `Waiting ${sec}s…`);
        const ne = nextEdge();
        if (ne && typeof setTimeout === 'function') setTimeout(() => execFrom(ne.toNode, steps + 1, []), sec * 1000);
      } else if (['SetPosition', 'MoveBy', 'SetRotation', 'RotateBy', 'SetScale', 'SetColor', 'SetVisible', 'SpawnNode', 'DestroyNode', 'SetVelocity', 'ApplyImpulse', 'Jump', 'ApplyForce', 'SetGravity', 'PlaySound', 'SetUIText', 'SetUIValue', 'PlayAnimation', 'ShakeCamera', 'SpawnParticles'].includes(n.type)) {
        const payload = n.type === 'SetColor' ? valIn('color', n.params.color)
          : n.type === 'Jump' ? valIn('force', n.params.force)
          : n.type === 'SetVisible' ? (String(valIn('visible', n.params.visible)) !== 'false')
          : n.type === 'SpawnNode' ? { type: valIn('type', n.params.type), name: valIn('name', n.params.name) }
          : n.type === 'SetUIText' ? valIn('text', n.params.text)
          : n.type === 'SetUIValue' ? valIn('value', n.params.value)
          : n.type === 'PlaySound' || n.type === 'PlayAnimation' ? valIn('clip', n.params.clip)
          : (valIn('pos', valIn('offset', valIn('rot', valIn('delta', valIn('scale', valIn('vel', valIn('impulse', valIn('force', n.params.pos || n.params.offset || n.params.rot || n.params.delta || n.params.scale || n.params.vel || n.params.impulse || n.params.force || [0, 0, 0])))))))));
        if (onRunNode) onRunNode(n.type, payload);
        log('info', `${n.type} → ${JSON.stringify(payload)}`);
        const ne = nextEdge(); if (ne) execFrom(ne.toNode, steps + 1, visited);
      } else if (n.type === 'EmitEvent') {
        log('info', 'EmitEvent: ' + String(valIn('name', n.params.name || 'pulse')));
        const ne = nextEdge(); if (ne) execFrom(ne.toNode, steps + 1, visited);
      } else {
        const ne = nextEdge(); if (ne) execFrom(ne.toNode, steps + 1, visited);
      }
    }

    function runFlow() {
      const events = graph.nodes.filter((n) => isEventNode(n.type));
      if (!events.length) { log('warning', 'Add an Event node to run the flow.'); return; }
      const visited = [];
      events.forEach((ev) => execFrom(ev.id, 0, visited));
      if (typeof setTimeout === 'function' && !container.hidden) flashPulse(visited);
    }

    // ---- Compile visual Flow graph directly to readable English-like FM Script ----
    function fmtVec(v) {
      return Array.isArray(v) ? `${v[0] ?? 0} ${v[1] ?? 0} ${v[2] ?? 0}` : '0 0 0';
    }
    function generateScript() {
      const out = ['# Generated from FM Flow: ' + (graph.name || 'MainFlow')];
      for (const [k, v] of Object.entries(graph.variables || {})) {
        out.push(`remember ${k} = ${typeof v === 'string' ? JSON.stringify(v) : v}`);
      }
      if (Object.keys(graph.variables || {}).length) out.push('');

      const emitChain = (nodeId, indent, seen = new Set()) => {
        if (seen.has(nodeId)) return;
        seen.add(nodeId);
        const n = graph.nodes.find((x) => x.id === nodeId);
        if (!n) return;
        const pad = '  '.repeat(indent);
        const next = (pin = 'exec') => graph.edges.find((e) => e.fromNode === nodeId && e.fromPin === pin);
        if (n.type === 'Print') out.push(`${pad}say ${JSON.stringify(String(n.params.text ?? ''))}`);
        else if (n.type === 'SetPosition') out.push(`${pad}move to ${fmtVec(n.params.pos)}`);
        else if (n.type === 'MoveBy') out.push(`${pad}move by ${fmtVec(n.params.offset)}`);
        else if (n.type === 'RotateBy') out.push(`${pad}turn by ${fmtVec(n.params.delta)}`);
        else if (n.type === 'SetScale') out.push(`${pad}scale to ${fmtVec(n.params.scale)}`);
        else if (n.type === 'Jump') out.push(`${pad}jump with force ${n.params.force ?? 8}`);
        else if (n.type === 'ApplyImpulse') out.push(`${pad}push by ${fmtVec(n.params.impulse)}`);
        else if (n.type === 'SetColor') out.push(`${pad}set color to ${JSON.stringify(String(n.params.color ?? 'gold'))}`);
        else if (n.type === 'SetVisible') out.push(`${pad}${String(n.params.visible) === 'false' ? 'hide self' : 'show self'}`);
        else if (n.type === 'SpawnNode') out.push(`${pad}spawn ${JSON.stringify(String(n.params.type || 'MeshInstance3D'))} named ${JSON.stringify(String(n.params.name || 'Spawned'))}`);
        else if (n.type === 'DestroyNode') out.push(`${pad}destroy self`);
        else if (n.type === 'EmitEvent') out.push(`${pad}emit ${JSON.stringify(String(n.params.name || 'pulse'))}`);
        else if (n.type === 'Delay') out.push(`${pad}wait ${n.params.seconds ?? 1} seconds`);
        else if (n.type === 'SetVar') out.push(`${pad}remember ${n.params.name || 'x'} = ${typeof n.params.value === 'string' ? JSON.stringify(n.params.value) : (n.params.value ?? 0)}`);
        else if (n.type === 'IncrementVar') out.push(`${pad}change ${n.params.name || 'x'} by ${n.params.amount ?? 1}`);
        else if (n.type === 'RepeatN') {
          out.push(`${pad}repeat ${n.params.times ?? 3} times`);
          const eb = next('body'); if (eb) emitChain(eb.toNode, indent + 1, new Set(seen));
          out.push(`${pad}end`);
          const ed = next('done'); if (ed) emitChain(ed.toNode, indent, seen);
          return;
        } else if (n.type === 'Branch') {
          out.push(`${pad}if true`);
          const et = next('true'); if (et) emitChain(et.toNode, indent + 1, new Set(seen));
          const ef = next('false');
          if (ef) { out.push(`${pad}else`); emitChain(ef.toNode, indent + 1, new Set(seen)); }
          out.push(`${pad}end`);
          return;
        } else if (n.type === 'Sequence') {
          ['then0', 'then1', 'then2'].forEach((p) => { const e = next(p); if (e) emitChain(e.toNode, indent, new Set(seen)); });
          return;
        }
        const ne = next();
        if (ne) emitChain(ne.toNode, indent, seen);
      };

      const events = graph.nodes.filter((n) => isEventNode(n.type));
      for (const ev of events) {
        if (ev.type === 'OnReady' || ev.type === 'Event') out.push('when ready');
        else if (ev.type === 'OnUpdate') out.push('when updated');
        else if (ev.type === 'OnKeyPressed') out.push(`when key ${JSON.stringify(ev.params.key || 'space')} pressed`);
        else if (ev.type === 'OnTimer') out.push(`when timer ${JSON.stringify(ev.params.timer || 'Timer')} finishes`);
        else if (ev.type === 'OnCollision') out.push(`when collides with ${JSON.stringify(ev.params.target || 'Wall')}`);
        else if (ev.type === 'OnClicked') out.push('when clicked');
        else out.push(`task ${String(ev.params.name || 'custom_event').replace(/[^A-Za-z0-9_]/g, '_')}`);
        const ne = graph.edges.find((e) => e.fromNode === ev.id && e.fromPin === 'exec');
        if (ne) emitChain(ne.toNode, 1, new Set([ev.id]));
        out.push('end');
        out.push('');
      }
      return out.join('\n').trim() + '\n';
    }

    function load(data, path) {
      if (data && Array.isArray(data.nodes)) {
        graph = Object.assign({ variables: {}, edges: [] }, data);
        nextId = graph.nodes.reduce((m, n) => Math.max(m, n.id || 0), 0) + 1;
      }
      if (path) { activePath = path; }
      if (varsOpen) renderVarsDrawer();
      render();
    }

    render();
    return {
      render, load, runFlow, validateFlow, deleteSelected, generateScript,
      nodeCount: () => Object.keys(NODE_DEFS).length,
      getJson: () => JSON.stringify(graph, null, 2),
    };
  }

  global.FMFlowEditor = { create: createFlowEditor, NODE_DEFS, PRESETS };
})(typeof window !== 'undefined' ? window : globalThis);
