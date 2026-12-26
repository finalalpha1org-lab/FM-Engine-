// ============================================================================
// FM Engine — CodeMirror 6 FM Script Editor (src-web/codemirror-fm.js)
// Mobile keyboard support + breakpoints + error/warning diagnostics + debug line
// ============================================================================
import { EditorState, StateField, StateEffect, RangeSet } from '@codemirror/state';
import { EditorView, keymap, lineNumbers, highlightActiveLine, highlightActiveLineGutter, gutter, GutterMarker, Decoration } from '@codemirror/view';
import { defaultKeymap, history, historyKeymap, indentWithTab } from '@codemirror/commands';
import { StreamLanguage, syntaxHighlighting, HighlightStyle, bracketMatching } from '@codemirror/language';
import { autocompletion, closeBrackets } from '@codemirror/autocomplete';
import { searchKeymap } from '@codemirror/search';
import { tags as t } from '@lezer/highlight';

const FM_KEYWORDS = new Set([
  'func', 'task', 'define', 'when', 'on', 'ready', 'updated', 'every', 'frame', 'key', 'pressed',
  'timer', 'finishes', 'collides', 'with', 'end', 'done', 'if', 'then', 'elif', 'else', 'otherwise',
  'while', 'do', 'for', 'from', 'to', 'in', 'repeat', 'times', 'wait', 'seconds', 'break', 'continue',
  'return', 'set', 'var', 'local', 'const', 'let', 'remember', 'change', 'increase', 'decrease', 'by',
  'try', 'catch', 'and', 'or', 'not', 'is', 'equals', 'above', 'below', 'over', 'under', 'least', 'most',
  'true', 'false', 'null', 'none', 'say', 'move', 'turn', 'rotate', 'scale', 'push', 'jump', 'emit', 'spawn',
]);

const FM_NATIVES = new Set([
  'translate', 'move_to', 'rotate', 'scale_to', 'set_velocity', 'impulse', 'set_color',
  'hide', 'show', 'destroy', 'spawn_node', 'pos_x', 'pos_y', 'pos_z', 'time', 'key', 'emit', 'print',
  'abs', 'sqrt', 'floor', 'ceil', 'round', 'sin', 'cos', 'tan', 'min', 'max', 'pow', 'clamp', 'lerp',
  'random', 'distance', 'len', 'str', 'int', 'float', 'bool', 'type_of', 'upper', 'lower', 'trim',
  'contains', 'split', 'join', 'slice', 'push', 'pop', 'keys', 'values', 'has', 'range',
]);

const fmScriptMode = StreamLanguage.define({
  startState: () => ({}),
  token(stream) {
    if (stream.eatSpace()) return null;
    if (stream.match('#') || stream.match('//')) { stream.skipToEnd(); return 'comment'; }
    if (stream.match(/"([^"\\]|\\.)*"/) || stream.match(/'([^'\\]|\\.)*'/)) return 'string';
    if (stream.match(/-?\d+(\.\d+)?/)) return 'number';
    if (stream.match(/[A-Za-z_]\w*/)) {
      const w = stream.current();
      if (FM_KEYWORDS.has(w.toLowerCase())) return 'keyword';
      if (FM_NATIVES.has(w)) return 'function';
      return 'variableName';
    }
    if (stream.match(/[+\-*/%=<>!&|]+/)) return 'operator';
    stream.next();
    return null;
  },
});

const fmTheme = EditorView.theme({
  '&': {
    backgroundColor: '#1a1e25',
    color: '#cdd3dc',
    height: '100%',
    width: '100%',
    fontSize: '14px',
    fontFamily: "ui-monospace, 'JetBrains Mono', 'Cascadia Code', Menlo, Consolas, monospace",
  },
  '.cm-scroller': {
    overflow: 'auto',
    lineHeight: '21px',
    touchAction: 'pan-x pan-y',
    WebkitOverflowScrolling: 'touch',
    cursor: 'text',
  },
  '.cm-content': {
    padding: '8px 10px 40px 4px',
    minHeight: '100%',
    caretColor: '#6fb0e8',
    touchAction: 'manipulation',
    userSelect: 'text',
    WebkitUserSelect: 'text',
  },
  '.cm-gutters': {
    backgroundColor: '#232933',
    color: '#5b6475',
    borderRight: '1px solid #171b21',
    userSelect: 'none',
  },
  '.cm-activeLine': { backgroundColor: '#2a303c80' },
  '.cm-activeLineGutter': { backgroundColor: '#313847', color: '#cdd3dc' },
  '.cm-fm-debug-line': { backgroundColor: '#3b4f26aa' },
  '.cm-cursor': { borderLeftColor: '#6fb0e8', borderLeftWidth: '2px' },
  '&.cm-focused .cm-selectionBackground, ::selection': { backgroundColor: '#3a5577' },
  '.cm-fm-err-dot': { color: '#ff6b6b', fontWeight: '700', paddingLeft: '3px', cursor: 'pointer' },
  '.cm-fm-warn-dot': { color: '#f0b44c', fontWeight: '700', paddingLeft: '3px', cursor: 'pointer' },
  '.cm-fm-bp-dot': { color: '#e5484d', fontWeight: '700', padding: '0 2px', cursor: 'pointer' },
  '.cm-fm-bp-gutter': { width: '14px', cursor: 'pointer' },
}, { dark: true });

const fmHighlight = HighlightStyle.define([
  { tag: t.keyword, color: '#ff8a80', fontWeight: '600' },
  { tag: t.function(t.variableName), color: '#6fb0e8' },
  { tag: t.string, color: '#9fe6a9' },
  { tag: t.number, color: '#e6b450' },
  { tag: t.comment, color: '#6c7688', fontStyle: 'italic' },
  { tag: t.operator, color: '#8ab4ff' },
]);

const setErrorsEffect = StateEffect.define();
const setBreakpointsEffect = StateEffect.define();
const setDebugLineEffect = StateEffect.define();

class DiagDotMarker extends GutterMarker {
  constructor(msg, sev) { super(); this.msg = msg; this.sev = sev; }
  toDOM() {
    const d = document.createElement('span');
    d.className = this.sev === 'warning' ? 'cm-fm-warn-dot' : 'cm-fm-err-dot';
    d.textContent = this.sev === 'warning' ? '▲' : '●';
    d.title = this.msg;
    return d;
  }
}

class BreakpointMarker extends GutterMarker {
  toDOM() {
    const d = document.createElement('span');
    d.className = 'cm-fm-bp-dot';
    d.textContent = '●';
    d.title = 'Breakpoint (click to remove)';
    return d;
  }
}

const errorGutterState = StateField.define({
  create: () => RangeSet.empty,
  update(set, tr) {
    set = set.map(tr.changes);
    for (const e of tr.effects) {
      if (e.is(setErrorsEffect)) {
        const byLine = new Map();
        for (const err of e.value) {
          const lineNo = Math.max(1, Math.min(tr.state.doc.lines, err.line || 1));
          const prev = byLine.get(lineNo);
          if (!prev || prev.severity === 'warning') byLine.set(lineNo, err);
        }
        const items = [];
        const sorted = Array.from(byLine.entries()).sort((a, b) => a[0] - b[0]);
        for (const [lineNo, err] of sorted) {
          const pos = tr.state.doc.line(lineNo).from;
          items.push(new DiagDotMarker(err.message, err.severity || 'error').range(pos));
        }
        return RangeSet.of(items, true);
      }
    }
    return set;
  },
});

const bpGutterState = StateField.define({
  create: () => RangeSet.empty,
  update(set, tr) {
    set = set.map(tr.changes);
    for (const e of tr.effects) {
      if (e.is(setBreakpointsEffect)) {
        const items = [];
        const sorted = Array.from(new Set(e.value)).sort((a, b) => a - b);
        for (const l of sorted) {
          const lineNo = Math.max(1, Math.min(tr.state.doc.lines, l));
          const pos = tr.state.doc.line(lineNo).from;
          items.push(new BreakpointMarker().range(pos));
        }
        return RangeSet.of(items, true);
      }
    }
    return set;
  },
});

const debugLineField = StateField.define({
  create: () => Decoration.none,
  update(deco, tr) {
    deco = deco.map(tr.changes);
    for (const e of tr.effects) {
      if (e.is(setDebugLineEffect)) {
        const lineNo = e.value;
        if (!lineNo || lineNo < 1 || lineNo > tr.state.doc.lines) return Decoration.none;
        const pos = tr.state.doc.line(lineNo).from;
        return Decoration.set([Decoration.line({ class: 'cm-fm-debug-line' }).range(pos)]);
      }
    }
    return deco;
  },
  provide: (f) => EditorView.decorations.from(f),
});

const fmErrGutter = gutter({
  class: 'cm-fm-err-gutter',
  markers: (v) => v.state.field(errorGutterState),
  initialSpacer: () => new DiagDotMarker('', 'error'),
});

const fmCompletions = (context) => {
  const word = context.matchBefore(/\w*/);
  if (!word || (word.from === word.to && !context.explicit)) return null;
  const options = [
    ...['func', 'const', 'var', 'set', 'if', 'elif', 'else', 'for', 'while', 'repeat', 'break', 'continue', 'return', 'try', 'catch', 'end', 'true', 'false', 'null', 'when ready', 'when updated', 'when key', 'remember', 'increase', 'decrease', 'say', 'move by', 'move to', 'turn by', 'scale to', 'set color to', 'wait'].map((label) => ({ label, type: 'keyword' })),
    ...Array.from(FM_NATIVES).map((n) => ({ label: n + '()', type: 'function', apply: n + '()' })),
  ];
  return { from: word.from, options };
};

export function mountCodeMirror(container, { onChange, onSave, onToggleBreakpoint } = {}) {
  let suppressChange = false;
  let breakpoints = new Set();

  const toggleBP = (lineNo) => {
    if (breakpoints.has(lineNo)) breakpoints.delete(lineNo);
    else breakpoints.add(lineNo);
    view.dispatch({ effects: setBreakpointsEffect.of(Array.from(breakpoints)) });
    if (onToggleBreakpoint) onToggleBreakpoint(Array.from(breakpoints));
  };

  const bpGutter = gutter({
    class: 'cm-fm-bp-gutter',
    markers: (v) => v.state.field(bpGutterState),
    initialSpacer: () => new BreakpointMarker(),
    domEventHandlers: {
      mousedown(view, line) {
        toggleBP(view.state.doc.lineAt(line.from).number);
        return true;
      },
      touchstart(view, line) {
        toggleBP(view.state.doc.lineAt(line.from).number);
        return true;
      },
    },
  });

  const view = new EditorView({
    state: EditorState.create({
      doc: '',
      extensions: [
        bpGutter,
        bpGutterState,
        lineNumbers(),
        fmErrGutter,
        errorGutterState,
        debugLineField,
        highlightActiveLineGutter(),
        highlightActiveLine(),
        history(),
        bracketMatching(),
        closeBrackets(),
        fmScriptMode,
        syntaxHighlighting(fmHighlight),
        fmTheme,
        EditorView.contentAttributes.of({
          contenteditable: 'true',
          inputmode: 'text',
          autocapitalize: 'off',
          autocorrect: 'off',
          autocomplete: 'off',
          spellcheck: 'false',
          enterkeyhint: 'enter',
          tabindex: '0',
          'aria-label': 'FM Script code editor',
        }),
        autocompletion({ override: [fmCompletions] }),
        keymap.of([
          indentWithTab,
          { key: 'Mod-s', run: () => { if (onSave) onSave(); return true; } },
          ...defaultKeymap,
          ...historyKeymap,
          ...searchKeymap,
        ]),
        EditorView.updateListener.of((u) => {
          if (u.docChanged && !suppressChange && onChange) onChange(u.state.doc.toString());
        }),
      ],
    }),
    parent: container,
  });

  // Ensure tapping empty editor area opens mobile soft keyboard immediately
  const ensureMobileFocus = (ev) => {
    if (ev.target && ev.target.closest && (ev.target.closest('.cm-fm-bp-gutter') || ev.target.closest('.cm-fm-err-gutter'))) return;
    if (!view.hasFocus) view.focus();
  };
  view.scrollDOM.addEventListener('pointerup', ensureMobileFocus);
  view.scrollDOM.addEventListener('click', ensureMobileFocus);

  return {
    getValue: () => view.state.doc.toString(),
    setValue(text) {
      suppressChange = true;
      view.dispatch({ changes: { from: 0, to: view.state.doc.length, insert: String(text || '') } });
      suppressChange = false;
    },
    setErrors(errors) {
      view.dispatch({ effects: setErrorsEffect.of(Array.isArray(errors) ? errors : []) });
    },
    setDebugLine(lineNo) {
      view.dispatch({ effects: setDebugLineEffect.of(lineNo || 0) });
      if (lineNo >= 1 && lineNo <= view.state.doc.lines) {
        const pos = view.state.doc.line(lineNo).from;
        view.dispatch({ effects: EditorView.scrollIntoView(pos, { y: 'center' }) });
      }
    },
    getBreakpoints: () => Array.from(breakpoints),
    clearBreakpoints() {
      breakpoints = new Set();
      view.dispatch({ effects: setBreakpointsEffect.of([]) });
    },
    goToLine(lineNo) {
      const clamped = Math.max(1, Math.min(view.state.doc.lines, lineNo || 1));
      const pos = view.state.doc.line(clamped).from;
      view.dispatch({ selection: { anchor: pos }, effects: EditorView.scrollIntoView(pos, { y: 'center' }) });
      view.focus();
    },
    setReadOnly(ro) {
      // Keep editor tappable/focusable cleanly; only dim visually when locked
      view.dom.style.opacity = ro ? '0.85' : '1';
      view.contentDOM.contentEditable = ro ? 'false' : 'true';
    },
    focus: () => view.focus(),
    destroy: () => {
      view.scrollDOM.removeEventListener('pointerup', ensureMobileFocus);
      view.scrollDOM.removeEventListener('click', ensureMobileFocus);
      view.destroy();
    },
  };
}
