// ============================================================================
// FM Engine — Dedicated 2D Canvas Workspace (web-preview/js/editor-2d.js)
// ----------------------------------------------------------------------------
// Completely independent 2D editor viewport (NOT an orthographic 3D view).
// Renders only 2D nodes (Node2D / Sprite2D) on a DPR-scaled HTML5 2D Canvas
// with its own pan/zoom camera, adaptive grid, X/Y origin axes, full
// interactive Select / Move (X/Y/XY) / Rotate (ring) / Scale (handles)
// gizmos, snap support, and mouse + multi-touch gestures (pinch zoom + pan).
// ============================================================================
(function (global) {
  'use strict';

  const PPU = 100; // pixels per world unit at zoom = 1
  const MIN_ZOOM = 0.08;
  const MAX_ZOOM = 12;
  const round3 = (v) => Math.round(v * 1000) / 1000;

  function clamp(v, lo, hi) { return v < lo ? lo : v > hi ? hi : v; }

  function colorToCss(c, alpha) {
    if (!Array.isArray(c)) return alpha !== undefined ? `rgba(110,190,245,${alpha})` : '#6ebef5';
    const r = Math.round(clamp(c[0], 0, 1) * 255);
    const g = Math.round(clamp(c[1], 0, 1) * 255);
    const b = Math.round(clamp(c[2], 0, 1) * 255);
    return alpha !== undefined ? `rgba(${r},${g},${b},${alpha})` : `rgb(${r},${g},${b})`;
  }

  function create(container, opts) {
    opts = opts || {};
    const getNodes = opts.getNodes || (() => []);
    const getSelection = opts.getSelection || (() => 0);
    const onSelect = opts.onSelect || (() => {});
    const onTransform = opts.onTransform || opts.onMove || (() => {});
    const onAddNode = opts.onAddNode || (() => {});
    const onSetTool = opts.onSetTool || (() => {});
    const onToggleSnap = opts.onToggleSnap || (() => {});

    // Camera & tool state (completely separate from 3D viewport camera)
    const cam = { x: 0, y: 0, zoom: 1, showGrid: true };
    let tool = 'move'; // select | move | rotate | scale
    let snap = false;
    let cssW = 800, cssH = 500, dpr = 1;
    let rafPending = false;
    let gizmoDrag = null; // { id, kind, startWorld, startScreen, origPos, origRot, origScale, curPos, curRot, curScale, startAngle, moved, parentRot }
    let panDrag = null;
    let pinchState = null;
    let touchedMulti = false;
    const pointers = new Map();

    // Build DOM
    container.replaceChildren();
    const bar = document.createElement('div');
    bar.className = 'vp2d-bar';

    const toolBtns = {};
    for (const [id, ico, title] of [
      ['select', '⬚', 'Select (Q)'],
      ['move', '✥', 'Move (W)'],
      ['rotate', '⟳', 'Rotate (E)'],
      ['scale', '⤡', 'Scale (R)'],
    ]) {
      const b = document.createElement('button');
      b.className = 'icon' + (id === tool ? ' on' : '');
      b.textContent = ico;
      b.title = title;
      b.addEventListener('click', () => { setTool(id); onSetTool(id); });
      toolBtns[id] = b;
      bar.append(b);
    }

    const btnSnap = document.createElement('button');
    btnSnap.className = 'icon';
    btnSnap.textContent = '⌗';
    btnSnap.title = 'Toggle Snap (Y)';
    btnSnap.addEventListener('click', () => { onToggleSnap(); });

    const sep0 = document.createElement('div');
    sep0.className = 'sep';

    const selShape = document.createElement('select');
    selShape.title = 'Add a 2D shape node';
    selShape.style.cssText = 'padding:2px 4px;font-size:12px';
    const placeholder = document.createElement('option');
    placeholder.value = '';
    placeholder.textContent = '＋ 2D Shape…';
    selShape.append(placeholder);
    for (const [mesh, label] of [
      ['quad', 'Rectangle'],
      ['triangle', 'Triangle'],
      ['circle', 'Circle'],
      ['polygon', 'Hexagon'],
      ['star', 'Star'],
      ['diamond', 'Diamond'],
    ]) {
      const opt = document.createElement('option');
      opt.value = mesh;
      opt.textContent = label;
      selShape.append(opt);
    }
    selShape.addEventListener('change', () => {
      const m = selShape.value;
      if (!m) return;
      const lbl = selShape.options[selShape.selectedIndex].textContent;
      onAddNode('Sprite2D', [round3(cam.x), round3(cam.y), 0], m, lbl);
      selShape.value = '';
      schedule();
    });

    const selNode2d = document.createElement('select');
    selNode2d.title = 'Add a 2D node (body, collider, area, camera)';
    selNode2d.style.cssText = 'padding:2px 4px;font-size:12px';
    const nodePh = document.createElement('option');
    nodePh.value = '';
    nodePh.textContent = '＋ 2D Node…';
    selNode2d.append(nodePh);
    for (const [nt, label] of [
      ['Node2D', 'Node2D'],
      ['Marker2D', 'Marker2D'],
      ['SpawnPoint2D', 'SpawnPoint2D'],
      ['Checkpoint2D', 'Checkpoint2D'],
      ['YSort2D', 'YSort2D'],
      ['CanvasGroup', 'CanvasGroup'],
      ['BackBufferCopy', 'BackBufferCopy'],
      ['RemoteTransform2D', 'RemoteTransform2D'],
      ['VisibleOnScreenNotifier2D', 'VisibleOnScreenNotifier2D'],
      ['VisibleOnScreenEnabler2D', 'VisibleOnScreenEnabler2D'],
      ['AnimatedSprite2D', 'AnimatedSprite2D'],
      ['SpriteMask2D', 'SpriteMask2D'],
      ['NinePatchRect2D', 'NinePatchRect2D'],
      ['Polygon2D', 'Polygon2D'],
      ['Line2D', 'Line2D'],
      ['Trail2D', 'Trail2D'],
      ['Text2D', 'Text2D'],
      ['MeshInstance2D', 'MeshInstance2D'],
      ['MultiMeshInstance2D', 'MultiMeshInstance2D'],
      ['TileMap2D', 'TileMap2D'],
      ['TileMapLayer', 'TileMapLayer'],
      ['ParallaxBackground', 'ParallaxBackground'],
      ['ParallaxLayer', 'ParallaxLayer'],
      ['Parallax2D', 'Parallax2D'],
      ['FogLayer2D', 'FogLayer2D'],
      ['LightBeam2D', 'LightBeam2D'],
      ['CharacterBody2D', 'CharacterBody2D'],
      ['RigidBody2D', 'RigidBody2D'],
      ['StaticBody2D', 'StaticBody2D'],
      ['OneWayPlatform2D', 'OneWayPlatform2D'],
      ['AnimatableBody2D', 'AnimatableBody2D'],
      ['SpringPlatform2D', 'SpringPlatform2D'],
      ['Area2D', 'Area2D'],
      ['TriggerArea2D', 'TriggerArea2D'],
      ['CollisionShape2D', 'CollisionShape2D'],
      ['Joint2D', 'Joint2D'],
      ['PinJoint2D', 'PinJoint2D'],
      ['DampedSpringJoint2D', 'DampedSpringJoint2D'],
      ['GrooveJoint2D', 'GrooveJoint2D'],
      ['RayCast2D', 'RayCast2D'],
      ['ShapeCast2D', 'ShapeCast2D'],
      ['Camera2D', 'Camera2D'],
      ['ScreenShake2D', 'ScreenShake2D'],
      ['PointLight2D', 'PointLight2D'],
      ['DirectionalLight2D', 'DirectionalLight2D'],
      ['LightOccluder2D', 'LightOccluder2D'],
      ['Skeleton2D', 'Skeleton2D'],
      ['Bone2D', 'Bone2D'],
      ['CPUParticles2D', 'CPUParticles2D'],
      ['AudioStreamPlayer2D', 'AudioStreamPlayer2D'],
      ['AudioListener2D', 'AudioListener2D'],
      ['Path2D', 'Path2D'],
      ['PathFollow2D', 'PathFollow2D'],
      ['NavigationRegion2D', 'NavigationRegion2D'],
      ['NavigationAgent2D', 'NavigationAgent2D'],
      ['NavigationObstacle2D', 'NavigationObstacle2D'],
      ['NavigationLink2D', 'NavigationLink2D'],
      ['TouchScreenButton', 'TouchScreenButton'],
      ['TouchJoystick2D', 'TouchJoystick2D'],
    ]) {
      const opt = document.createElement('option');
      opt.value = nt;
      opt.textContent = label;
      selNode2d.append(opt);
    }
    selNode2d.addEventListener('change', () => {
      const nt = selNode2d.value;
      if (!nt) return;
      onAddNode(nt, [round3(cam.x), round3(cam.y), 0], '', nt);
      selNode2d.value = '';
      schedule();
    });
    const btnNode2d = selNode2d;

    const selUI2d = document.createElement('select');
    selUI2d.title = 'Add a UI / Control node inside 2D workspace';
    selUI2d.style.cssText = 'padding:2px 4px;font-size:12px';
    const uiPh = document.createElement('option');
    uiPh.value = '';
    uiPh.textContent = '＋ UI…';
    selUI2d.append(uiPh);
    for (const [ut, label] of [
      ['CanvasLayer', 'CanvasLayer'],
      ['Control', 'Control'],
      ['Panel', 'Panel'],
      ['Label', 'Label'],
      ['RichTextLabel', 'RichTextLabel'],
      ['Button', 'Button'],
      ['TextureButton', 'TextureButton'],
      ['CheckBox', 'CheckBox'],
      ['ToggleSwitch', 'ToggleSwitch'],
      ['OptionButton', 'OptionButton'],
      ['HSlider', 'HSlider'],
      ['ProgressBar', 'ProgressBar'],
      ['HealthBarUI', 'HealthBarUI'],
      ['LineEdit', 'LineEdit'],
      ['TextEdit', 'TextEdit'],
      ['ColorRect', 'ColorRect'],
      ['TextureRect', 'TextureRect'],
      ['HBoxContainer', 'HBoxContainer'],
      ['VBoxContainer', 'VBoxContainer'],
      ['GridContainer', 'GridContainer'],
      ['ScrollContainer', 'ScrollContainer'],
      ['TabContainer', 'TabContainer'],
      ['VirtualJoystickUI', 'VirtualJoystickUI'],
      ['MinimapControl', 'MinimapControl'],
      ['CrosshairUI', 'CrosshairUI'],
      ['Window', 'Window'],
    ]) {
      const opt = document.createElement('option');
      opt.value = ut;
      opt.textContent = label;
      selUI2d.append(opt);
    }
    selUI2d.addEventListener('change', () => {
      const ut = selUI2d.value;
      if (!ut) return;
      onAddNode(ut, [round3(cam.x), round3(cam.y), 0], '', ut);
      selUI2d.value = '';
      schedule();
    });

    const sep = document.createElement('div');
    sep.className = 'sep';

    const btnGrid = document.createElement('button');
    btnGrid.textContent = 'Grid';
    btnGrid.className = 'on';
    btnGrid.addEventListener('click', () => {
      cam.showGrid = !cam.showGrid;
      btnGrid.classList.toggle('on', cam.showGrid);
      schedule();
    });

    const btnReset = document.createElement('button');
    btnReset.textContent = 'Reset';
    btnReset.title = 'Center 2D camera on origin (0, 0) at 100%';
    btnReset.addEventListener('click', () => { resetView(); });

    const btnZoomOut = document.createElement('button');
    btnZoomOut.className = 'icon';
    btnZoomOut.textContent = '−';
    btnZoomOut.title = 'Zoom out';
    btnZoomOut.addEventListener('click', () => { zoomAt(cssW / 2, cssH / 2, 1 / 1.25); });

    const zoomLbl = document.createElement('span');
    zoomLbl.className = 'mono dim vp2d-zoom';
    zoomLbl.textContent = '100%';

    const btnZoomIn = document.createElement('button');
    btnZoomIn.className = 'icon';
    btnZoomIn.textContent = '+';
    btnZoomIn.title = 'Zoom in';
    btnZoomIn.addEventListener('click', () => { zoomAt(cssW / 2, cssH / 2, 1.25); });

    const grow = document.createElement('div');
    grow.className = 'grow';

    const hint = document.createElement('span');
    hint.className = 'dim vp2d-hint';
    hint.textContent = 'Gizmo drag to transform · drag empty to pan · pinch/wheel zoom';

    bar.append(btnSnap, sep0, selShape, btnNode2d, selUI2d, sep, btnGrid, btnReset, btnZoomOut, zoomLbl, btnZoomIn, grow, hint);

    const stage = document.createElement('div');
    stage.className = 'vp2d-stage';
    const canvas = document.createElement('canvas');
    canvas.className = 'vp2d-canvas';
    canvas.tabIndex = 0;
    const info = document.createElement('div');
    info.className = 'vp2d-info';
    const emptyHint = document.createElement('div');
    emptyHint.className = 'vp2d-empty';
    emptyHint.textContent = '2D Workspace — pick ＋ 2D Shape… or ＋ Node2D above to create a 2D node';

    stage.append(canvas, info, emptyHint);
    container.append(bar, stage);

    const ctx = canvas.getContext('2d');

    function setTool(t) {
      tool = t || 'move';
      for (const k of Object.keys(toolBtns)) toolBtns[k].classList.toggle('on', k === tool);
      schedule();
    }

    function setSnap(v) {
      snap = !!v;
      btnSnap.classList.toggle('on', snap);
    }

    function worldToScreen(wx, wy) {
      return [
        cssW * 0.5 + (wx - cam.x) * PPU * cam.zoom,
        cssH * 0.5 - (wy - cam.y) * PPU * cam.zoom,
      ];
    }

    function screenToWorld(sx, sy) {
      return [
        cam.x + (sx - cssW * 0.5) / (PPU * cam.zoom),
        cam.y - (sy - cssH * 0.5) / (PPU * cam.zoom),
      ];
    }

    function zoomAt(sx, sy, factor) {
      const before = screenToWorld(sx, sy);
      cam.zoom = clamp(cam.zoom * factor, MIN_ZOOM, MAX_ZOOM);
      const after = screenToWorld(sx, sy);
      cam.x += before[0] - after[0];
      cam.y += before[1] - after[1];
      updateZoomLabel();
      schedule();
    }

    function resetView() {
      cam.x = 0;
      cam.y = 0;
      cam.zoom = 1;
      updateZoomLabel();
      schedule();
    }

    function updateZoomLabel() {
      zoomLbl.textContent = Math.round(cam.zoom * 100) + '%';
    }

    function fit() {
      const r = stage.getBoundingClientRect();
      const w = Math.max(1, Math.round(r.width));
      const h = Math.max(1, Math.round(r.height));
      const nextDpr = Math.min(window.devicePixelRatio || 1, 2);
      if (w !== cssW || h !== cssH || nextDpr !== dpr || canvas.width !== Math.round(w * nextDpr) || canvas.height !== Math.round(h * nextDpr)) {
        cssW = w;
        cssH = h;
        dpr = nextDpr;
        canvas.width = Math.max(1, Math.round(w * dpr));
        canvas.height = Math.max(1, Math.round(h * dpr));
      }
      return { w: cssW, h: cssH };
    }

    const NODE2D_TYPES = new Set([
      'Node2D', 'Marker2D', 'SpawnPoint2D', 'Checkpoint2D', 'YSort2D', 'CanvasGroup',
      'BackBufferCopy', 'RemoteTransform2D', 'VisibleOnScreenNotifier2D', 'VisibleOnScreenEnabler2D', 'Sprite2D', 'AnimatedSprite2D',
      'SpriteMask2D', 'NinePatchRect2D', 'Polygon2D', 'Line2D', 'Trail2D', 'Text2D',
      'MeshInstance2D', 'MultiMeshInstance2D', 'TileMap2D', 'TileMapLayer', 'ParallaxBackground', 'ParallaxLayer',
      'Parallax2D', 'FogLayer2D', 'LightBeam2D', 'StaticBody2D', 'OneWayPlatform2D', 'RigidBody2D',
      'CharacterBody2D', 'AnimatableBody2D', 'SpringPlatform2D', 'Area2D', 'TriggerArea2D', 'CollisionShape2D',
      'Joint2D', 'PinJoint2D', 'DampedSpringJoint2D', 'GrooveJoint2D', 'RayCast2D', 'ShapeCast2D',
      'Camera2D', 'ScreenShake2D', 'PointLight2D', 'DirectionalLight2D', 'LightOccluder2D', 'Skeleton2D',
      'Bone2D', 'CPUParticles2D', 'AudioStreamPlayer2D', 'AudioListener2D', 'Path2D', 'PathFollow2D',
      'NavigationRegion2D', 'NavigationAgent2D', 'NavigationObstacle2D', 'NavigationLink2D', 'TouchScreenButton', 'TouchJoystick2D',
      'CollisionObject2D', 'PhysicsBody2D', 'CollisionPolygon2D', 'WorldBoundaryShape2D', 'SegmentShape2D', 'RectangleShape2D',
      'CircleShape2D', 'CapsuleShape2D', 'PolygonCollider2D', 'Light2D', 'GPUParticles2D', 'AudioStreamPolyphonic2D',
      'RemoteTransformGroup2D', 'AnimatedTexture2D', 'PolygonPathFinder2D', 'VisibilityEnabler2D', 'ScreenNotifier2D', 'PhysicalBone2D',
      'SkeletonModification2D', 'LookAt2D', 'NinePatchSprite2D', 'ColorRect2D', 'GradientRect2D', 'CanvasTextureNode',
      'TileMapPattern2D', 'ShadowCaster2D', 'Water2D', 'Foliage2D', 'PlatformMover2D', 'Rope2D',
      'Rectangle2D', 'Triangle2D', 'Circle2D', 'PolygonShape2D', 'Star2D', 'Diamond2D',
    ]);
    const UI_2D_TYPES = new Set([
      'Control', 'CanvasLayer', 'CanvasModulate', 'Panel', 'PanelContainer', 'MarginContainer',
      'CenterContainer', 'AspectRatioContainer', 'HBoxContainer', 'VBoxContainer', 'GridContainer', 'HFlowContainer',
      'VFlowContainer', 'ScrollContainer', 'TabContainer', 'SplitContainer', 'HSplitContainer', 'VSplitContainer',
      'FoldableContainer', 'SubViewportContainer', 'ColorRect', 'ReferenceRect', 'NinePatchRect', 'TextureRect',
      'Label', 'RichTextLabel', 'FloatingTextUI', 'Button', 'TextureButton', 'LinkButton',
      'MenuButton', 'ColorPickerButton', 'CheckBox', 'RadioButton', 'ToggleSwitch', 'OptionButton',
      'HSlider', 'VSlider', 'SpinBox', 'LineEdit', 'TextEdit', 'CodeEdit',
      'HScrollBar', 'VScrollBar', 'ProgressBar', 'HealthBarUI', 'ItemList', 'Tree',
      'GraphEdit', 'GraphNode', 'MinimapControl', 'CrosshairUI', 'VirtualJoystickUI', 'HSeparator',
      'VSeparator', 'TooltipPanel', 'Popup', 'PopupPanel', 'PopupMenu', 'Window',
      'AcceptDialog', 'ConfirmationDialog', 'FileDialog', 'BaseButton', 'Range', 'Container',
      'BoxContainer', 'FlowContainer', 'TextureProgressBar', 'ColorPicker', 'ColorRectUI', 'VideoStreamPlayer',
      'MenuBar', 'CharFXLabel', 'StatusBar', 'Toolbar', 'DockContainer', 'BreadcrumbBar',
      'AvatarWidget', 'BadgeWidget', 'CardWidget', 'CarouselContainer', 'ModalBackdrop', 'ToastNotification',
      'Snackbar', 'Accordion', 'DrawerPanel', 'SearchBar', 'TagInput', 'KeybindButton',
      'SettingsPanel', 'Slider2D', 'CurveEditor', 'GradientEditor', 'TimelineControl', 'AssetBrowserUI',
      'InspectorControl', 'SceneTreeControl', 'DialogBoxUI', 'InventoryGridUI', 'QuestTrackerUI', 'ChatBoxUI',
      'ScoreboardUI', 'LoadingScreenUI',
    ]);
    const is2DNode = (n) => !!n && (NODE2D_TYPES.has(n.type) || UI_2D_TYPES.has(n.type));

    function get2DItems() {
      const all = getNodes() || [];
      const byId = new Map();
      for (const n of all) byId.set(n.id, n);

      const items = [];
      for (const n of all) {
        if (!is2DNode(n)) continue;
        const active = gizmoDrag && gizmoDrag.id === n.id;
        const pos = active ? gizmoDrag.curPos : (n.position || [0, 0, 0]);
        const rot = active ? gizmoDrag.curRot : (n.rotation || [0, 0, 0]);
        const scl = active ? gizmoDrag.curScale : (n.scale || [1, 1, 1]);

        let wx = 0, wy = 0, wrot = 0, wsx = 1, wsy = 1, visible = n.visible !== false;
        const chain = [Object.assign({}, n, { position: pos, rotation: rot, scale: scl })];
        let p = byId.get(n.parent);
        let guard = 0;
        while (p && is2DNode(p) && guard++ < 64) {
          if (p.visible === false) visible = false;
          chain.push(p);
          p = byId.get(p.parent);
        }
        chain.reverse();
        for (const c of chain) {
          const cp = c.position || [0, 0, 0];
          const cr = ((c.rotation && c.rotation[2]) || 0) * Math.PI / 180;
          const cs = c.scale || [1, 1, 1];
          const cos = Math.cos(wrot), sin = Math.sin(wrot);
          wx += (cp[0] * wsx) * cos - (cp[1] * wsy) * sin;
          wy += (cp[0] * wsx) * sin + (cp[1] * wsy) * cos;
          wrot += cr;
          wsx *= (cs[0] !== undefined ? cs[0] : 1);
          wsy *= (cs[1] !== undefined ? cs[1] : 1);
        }
        const parent2D = is2DNode(byId.get(n.parent)) ? byId.get(n.parent) : null;
        items.push({
          node: n,
          wx, wy,
          rot: wrot,
          sx: wsx, sy: wsy,
          visible,
          parent2D,
          parentRot: parent2D ? ((parent2D.rotation && parent2D.rotation[2]) || 0) * Math.PI / 180 : 0,
        });
      }
      return items;
    }

    function hitGizmoHandle(sx, sy, selItem) {
      if (!selItem || tool === 'select') return null;
      const [ox, oy] = worldToScreen(selItem.wx, selItem.wy);
      const dx = sx - ox;
      const dy = sy - oy;
      const dist = Math.hypot(dx, dy);

      if (tool === 'move') {
        const len = 62;
        if (dx >= 12 && dx <= len + 18 && Math.abs(dy) <= 16) return 'move-x';
        if (dy <= -12 && dy >= -len - 18 && Math.abs(dx) <= 16) return 'move-y';
        if (Math.abs(dx) <= 16 && Math.abs(dy) <= 16) return 'move-xy';
      } else if (tool === 'rotate') {
        const r = 56;
        if (Math.abs(dist - r) <= 18) return 'rotate';
      } else if (tool === 'scale') {
        const len = 60;
        if (dx >= 12 && dx <= len + 18 && Math.abs(dy) <= 16) return 'scale-x';
        if (dy <= -12 && dy >= -len - 18 && Math.abs(dx) <= 16) return 'scale-y';
        if (Math.abs(dx) <= 16 && Math.abs(dy) <= 16) return 'scale-xy';
      }
      return null;
    }

    function hitTestNode(sx, sy) {
      const [wx, wy] = screenToWorld(sx, sy);
      const items = get2DItems();
      const handleRadiusWorld = 20 / (PPU * cam.zoom);
      for (let i = items.length - 1; i >= 0; i--) {
        const it = items[i];
        if (!it.visible) continue;
        const dx = wx - it.wx;
        const dy = wy - it.wy;
        if (UI_2D_TYPES.has(it.node.type)) {
          const c = Math.cos(-it.rot), s = Math.sin(-it.rot);
          const lx = dx * c - dy * s;
          const ly = dx * s + dy * c;
          const hw = Math.max(48, Math.abs(it.sx) * 70 * cam.zoom) / (PPU * cam.zoom);
          const hh = Math.max(15, Math.abs(it.sy) * 22 * cam.zoom) / (PPU * cam.zoom);
          if (Math.abs(lx) <= hw && Math.abs(ly) <= hh) return it;
        } else if (it.node.type === 'Sprite2D' || it.node.type === 'AnimatedSprite2D' || it.node.type === 'CollisionShape2D' || it.node.type === 'Area2D' || it.node.type === 'TileMap2D' || it.node.type === 'TileMapLayer') {
          const c = Math.cos(-it.rot), s = Math.sin(-it.rot);
          const lx = dx * c - dy * s;
          const ly = dx * s + dy * c;
          const hw = Math.max(Math.abs(it.sx) * 0.5, handleRadiusWorld * 0.7);
          const hh = Math.max(Math.abs(it.sy) * 0.5, handleRadiusWorld * 0.7);
          if (Math.abs(lx) <= hw && Math.abs(ly) <= hh) return it;
        } else {
          if (Math.hypot(dx, dy) <= handleRadiusWorld) return it;
        }
      }
      return null;
    }

    function niceGridStep(minPx) {
      const targetWorld = minPx / (PPU * cam.zoom);
      const pow = Math.pow(10, Math.floor(Math.log10(Math.max(1e-5, targetWorld))));
      const rel = targetWorld / pow;
      if (rel <= 1) return pow;
      if (rel <= 2) return 2 * pow;
      if (rel <= 5) return 5 * pow;
      return 10 * pow;
    }

    function drawArrow(x1, y1, x2, y2, color) {
      const ang = Math.atan2(y2 - y1, x2 - x1);
      ctx.strokeStyle = color;
      ctx.fillStyle = color;
      ctx.lineWidth = 3;
      ctx.beginPath();
      ctx.moveTo(x1, y1);
      ctx.lineTo(x2, y2);
      ctx.stroke();
      ctx.beginPath();
      ctx.moveTo(x2, y2);
      ctx.lineTo(x2 - 11 * Math.cos(ang - 0.45), y2 - 11 * Math.sin(ang - 0.45));
      ctx.lineTo(x2 - 11 * Math.cos(ang + 0.45), y2 - 11 * Math.sin(ang + 0.45));
      ctx.closePath();
      ctx.fill();
    }

    function drawScaleHandle(x1, y1, x2, y2, color) {
      ctx.strokeStyle = color;
      ctx.fillStyle = color;
      ctx.lineWidth = 3;
      ctx.beginPath();
      ctx.moveTo(x1, y1);
      ctx.lineTo(x2, y2);
      ctx.stroke();
      ctx.fillRect(x2 - 5, y2 - 5, 10, 10);
    }

    function drawGizmo(it) {
      if (tool === 'select') return;
      const [ox, oy] = worldToScreen(it.wx, it.wy);
      ctx.save();
      ctx.translate(ox, oy);
      if (tool === 'move') {
        drawArrow(0, 0, 62, 0, '#f0505a');
        drawArrow(0, 0, 0, -62, '#8ad94e');
        ctx.fillStyle = '#ffd166';
        ctx.strokeStyle = '#1d2229';
        ctx.lineWidth = 1.5;
        ctx.fillRect(-7, -7, 14, 14);
        ctx.strokeRect(-7, -7, 14, 14);
      } else if (tool === 'rotate') {
        ctx.strokeStyle = '#4fc3f7';
        ctx.lineWidth = 3.5;
        ctx.beginPath();
        ctx.arc(0, 0, 56, 0, Math.PI * 2);
        ctx.stroke();
        const deg = (it.rot * 180 / Math.PI);
        const hx = Math.cos(-it.rot) * 56;
        const hy = Math.sin(-it.rot) * 56;
        ctx.strokeStyle = '#ffe08a';
        ctx.lineWidth = 1.5;
        ctx.beginPath(); ctx.moveTo(0, 0); ctx.lineTo(hx, hy); ctx.stroke();
        ctx.fillStyle = '#ffe08a';
        ctx.beginPath(); ctx.arc(hx, hy, 6.5, 0, Math.PI * 2); ctx.fill();
        if (gizmoDrag && gizmoDrag.kind === 'rotate') {
          ctx.fillStyle = '#ffe08a';
          ctx.font = '600 11px ui-monospace, monospace';
          ctx.fillText(Math.round(deg) + '°', hx + 10, hy - 6);
        }
      } else if (tool === 'scale') {
        drawScaleHandle(0, 0, 60, 0, '#f0505a');
        drawScaleHandle(0, 0, 0, -60, '#8ad94e');
        ctx.fillStyle = '#ffd166';
        ctx.strokeStyle = '#1d2229';
        ctx.lineWidth = 1.5;
        ctx.fillRect(-7, -7, 14, 14);
        ctx.strokeRect(-7, -7, 14, 14);
      }
      ctx.restore();
    }

    function render() {
      rafPending = false;
      if (!ctx || container.hidden) return;
      fit();
      if (cssW <= 1 || cssH <= 1) return;

      ctx.save();
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      ctx.fillStyle = '#181d24';
      ctx.fillRect(0, 0, cssW, cssH);

      const [minX, maxY] = screenToWorld(0, 0);
      const [maxX, minY] = screenToWorld(cssW, cssH);

      if (cam.showGrid) {
        const major = niceGridStep(80);
        const minor = major / 4;
        if (minor * PPU * cam.zoom >= 10) {
          ctx.beginPath();
          ctx.strokeStyle = 'rgba(255,255,255,0.045)';
          ctx.lineWidth = 1;
          const x0 = Math.floor(minX / minor) * minor;
          const y0 = Math.floor(minY / minor) * minor;
          for (let x = x0; x <= maxX; x += minor) {
            const sx = Math.round(worldToScreen(x, 0)[0]) + 0.5;
            ctx.moveTo(sx, 0); ctx.lineTo(sx, cssH);
          }
          for (let y = y0; y <= maxY; y += minor) {
            const sy = Math.round(worldToScreen(0, y)[1]) + 0.5;
            ctx.moveTo(0, sy); ctx.lineTo(cssW, sy);
          }
          ctx.stroke();
        }
        ctx.beginPath();
        ctx.strokeStyle = 'rgba(255,255,255,0.11)';
        ctx.lineWidth = 1;
        const x0 = Math.floor(minX / major) * major;
        const y0 = Math.floor(minY / major) * major;
        for (let x = x0; x <= maxX; x += major) {
          const sx = Math.round(worldToScreen(x, 0)[0]) + 0.5;
          ctx.moveTo(sx, 0); ctx.lineTo(sx, cssH);
        }
        for (let y = y0; y <= maxY; y += major) {
          const sy = Math.round(worldToScreen(0, y)[1]) + 0.5;
          ctx.moveTo(0, sy); ctx.lineTo(cssW, sy);
        }
        ctx.stroke();

        ctx.fillStyle = 'rgba(190,202,220,0.42)';
        ctx.font = '10px ui-monospace, Menlo, Consolas, monospace';
        ctx.textAlign = 'left';
        ctx.textBaseline = 'top';
        const [originSx, originSy] = worldToScreen(0, 0);
        const labelY = clamp(originSy + 4, 4, cssH - 16);
        const labelX = clamp(originSx + 5, 4, cssW - 36);
        const prec = major < 1 ? Math.ceil(-Math.log10(major)) : 0;
        for (let x = x0; x <= maxX; x += major) {
          if (Math.abs(x) < major * 0.01) continue;
          ctx.fillText(x.toFixed(prec), worldToScreen(x, 0)[0] + 3, labelY);
        }
        for (let y = y0; y <= maxY; y += major) {
          if (Math.abs(y) < major * 0.01) continue;
          ctx.fillText(y.toFixed(prec), labelX, worldToScreen(0, y)[1] + 2);
        }
      }

      // Origin axes
      const [ox, oy] = worldToScreen(0, 0);
      ctx.lineWidth = 1.5;
      if (oy >= -2 && oy <= cssH + 2) {
        ctx.strokeStyle = 'rgba(240,80,90,0.85)';
        ctx.beginPath(); ctx.moveTo(0, oy); ctx.lineTo(cssW, oy); ctx.stroke();
      }
      if (ox >= -2 && ox <= cssW + 2) {
        ctx.strokeStyle = 'rgba(138,217,78,0.85)';
        ctx.beginPath(); ctx.moveTo(ox, 0); ctx.lineTo(ox, cssH); ctx.stroke();
      }

      const items = get2DItems();
      const selId = getSelection();
      emptyHint.hidden = items.length > 0;
      let selItem = null;

      for (const it of items) {
        if (!it.visible) continue;
        const [sx, sy] = worldToScreen(it.wx, it.wy);
        const isSel = it.node.id === selId;
        if (isSel) selItem = it;

        ctx.save();
        ctx.translate(sx, sy);
        ctx.rotate(-it.rot);
        if (it.node.type === 'Sprite2D' || it.node.type === 'AnimatedSprite2D') {
          const w = Math.abs(it.sx) * PPU * cam.zoom;
          const h = Math.abs(it.sy) * PPU * cam.zoom;
          const hw = w * 0.5, hh = h * 0.5;
          const shape = it.node.mesh || 'quad';
          ctx.beginPath();
          if (shape === 'triangle') {
            ctx.moveTo(0, -hh);
            ctx.lineTo(hw, hh * 0.866);
            ctx.lineTo(-hw, hh * 0.866);
            ctx.closePath();
          } else if (shape === 'circle') {
            ctx.ellipse(0, 0, Math.max(1, hw), Math.max(1, hh), 0, 0, Math.PI * 2);
          } else if (shape === 'polygon') {
            for (let i = 0; i < 6; i++) {
              const a = (i / 6) * Math.PI * 2 - Math.PI * 0.5;
              const px = Math.cos(a) * hw, py = Math.sin(a) * hh;
              if (i === 0) ctx.moveTo(px, py); else ctx.lineTo(px, py);
            }
            ctx.closePath();
          } else if (shape === 'star') {
            for (let i = 0; i < 10; i++) {
              const a = (i / 10) * Math.PI * 2 - Math.PI * 0.5;
              const f = i % 2 === 0 ? 1 : 0.44;
              const px = Math.cos(a) * hw * f, py = Math.sin(a) * hh * f;
              if (i === 0) ctx.moveTo(px, py); else ctx.lineTo(px, py);
            }
            ctx.closePath();
          } else if (shape === 'diamond') {
            ctx.moveTo(0, -hh);
            ctx.lineTo(hw * 0.84, 0);
            ctx.lineTo(0, hh);
            ctx.lineTo(-hw * 0.84, 0);
            ctx.closePath();
          } else {
            ctx.rect(-hw, -hh, w, h);
          }
          ctx.fillStyle = colorToCss(it.node.color, 0.92);
          ctx.fill();
          ctx.strokeStyle = isSel ? '#ffb84d' : 'rgba(255,255,255,0.45)';
          ctx.lineWidth = isSel ? 2.5 : 1;
          ctx.stroke();
        } else if (it.node.type === 'CollisionShape2D' || it.node.type === 'Area2D') {
          const w = Math.abs(it.sx) * PPU * cam.zoom;
          const h = Math.abs(it.sy) * PPU * cam.zoom;
          const hw = w * 0.5, hh = h * 0.5;
          const sh = it.node.shape || 'rect';
          const isArea = it.node.type === 'Area2D';
          ctx.beginPath();
          if (sh === 'circle') {
            ctx.ellipse(0, 0, Math.max(2, hw), Math.max(2, hh), 0, 0, Math.PI * 2);
          } else if (sh === 'capsule') {
            const r = Math.min(hw, hh);
            ctx.roundRect(-hw, -hh, w, h, r);
          } else {
            ctx.rect(-hw, -hh, w, h);
          }
          ctx.fillStyle = isArea ? 'rgba(71,216,242,0.14)' : 'rgba(95,224,138,0.14)';
          ctx.fill();
          ctx.setLineDash([6, 4]);
          ctx.strokeStyle = isSel ? '#ffb84d' : (isArea ? '#47d8f2' : '#5fe08a');
          ctx.lineWidth = isSel ? 2.5 : 1.75;
          ctx.stroke();
          ctx.setLineDash([]);
        } else if (it.node.type === 'Camera2D') {
          const z = Math.max(0.1, Number(it.node.zoom) || 1);
          const cw = (2.8 / z) * PPU * cam.zoom;
          const ch = (1.6 / z) * PPU * cam.zoom;
          ctx.strokeStyle = isSel ? '#ffb84d' : '#d7b6f5';
          ctx.lineWidth = isSel ? 2.5 : 1.5;
          ctx.setLineDash([8, 4]);
          ctx.strokeRect(-cw * 0.5, -ch * 0.5, cw, ch);
          ctx.setLineDash([]);
          ctx.beginPath(); ctx.arc(0, 0, 5, 0, Math.PI * 2); ctx.stroke();
        } else if (it.node.type === 'PointLight2D' || it.node.type === 'DirectionalLight2D') {
          const r = 36 * cam.zoom;
          const grad = ctx.createRadialGradient(0, 0, 2, 0, 0, Math.max(8, r));
          grad.addColorStop(0, colorToCss(it.node.color, 0.55));
          grad.addColorStop(1, colorToCss(it.node.color, 0.0));
          ctx.fillStyle = grad;
          ctx.beginPath(); ctx.arc(0, 0, Math.max(8, r), 0, Math.PI * 2); ctx.fill();
          ctx.strokeStyle = isSel ? '#ffb84d' : '#ffe08a';
          ctx.lineWidth = isSel ? 2.5 : 1.5;
          ctx.beginPath(); ctx.arc(0, 0, 8, 0, Math.PI * 2); ctx.stroke();
        } else if (it.node.type === 'TileMap2D') {
          const w = Math.abs(it.sx) * PPU * cam.zoom;
          const h = Math.abs(it.sy) * PPU * cam.zoom;
          ctx.strokeStyle = isSel ? '#ffb84d' : '#7cb6ff';
          ctx.lineWidth = isSel ? 2.5 : 1.5;
          ctx.strokeRect(-w * 0.5, -h * 0.5, w, h);
          ctx.beginPath();
          for (let i = 1; i < 4; i++) {
            const x = -w * 0.5 + (w * i) / 4;
            const y = -h * 0.5 + (h * i) / 4;
            ctx.moveTo(x, -h * 0.5); ctx.lineTo(x, h * 0.5);
            ctx.moveTo(-w * 0.5, y); ctx.lineTo(w * 0.5, y);
          }
          ctx.stroke();
        } else if (it.node.type === 'Marker2D') {
          ctx.strokeStyle = isSel ? '#ffb84d' : '#f2c14e';
          ctx.lineWidth = isSel ? 2.5 : 1.75;
          ctx.beginPath();
          ctx.moveTo(-12, 0); ctx.lineTo(12, 0);
          ctx.moveTo(0, -12); ctx.lineTo(0, 12);
          ctx.stroke();
        } else if (it.node.type === 'RayCast2D' || it.node.type === 'ShapeCast2D') {
          const len = Math.max(24, 56 * cam.zoom);
          ctx.strokeStyle = isSel ? '#ffb84d' : '#ff9e66';
          ctx.lineWidth = isSel ? 2.5 : 2;
          ctx.beginPath(); ctx.moveTo(0, 0); ctx.lineTo(0, len); ctx.stroke();
          ctx.beginPath(); ctx.moveTo(-5, len - 8); ctx.lineTo(0, len); ctx.lineTo(5, len - 8); ctx.stroke();
        } else if (it.node.type === 'Line2D' || it.node.type === 'Path2D') {
          const w = Math.max(30, 80 * cam.zoom);
          ctx.strokeStyle = isSel ? '#ffb84d' : (it.node.type === 'Path2D' ? '#8ef5c4' : '#7cb6ff');
          ctx.lineWidth = isSel ? 3 : 2;
          ctx.beginPath();
          ctx.moveTo(-w * 0.6, 12); ctx.quadraticCurveTo(0, -28 * cam.zoom, w * 0.6, 12);
          ctx.stroke();
        } else if (it.node.type === 'Polygon2D' || it.node.type === 'NavigationRegion2D' || it.node.type === 'TouchScreenButton') {
          const r = 34 * cam.zoom;
          ctx.beginPath();
          for (let i = 0; i < 5; i++) {
            const a = (i / 5) * Math.PI * 2 - Math.PI / 2;
            const px = Math.cos(a) * r, py = Math.sin(a) * r;
            if (i === 0) ctx.moveTo(px, py); else ctx.lineTo(px, py);
          }
          ctx.closePath();
          const col = it.node.type === 'NavigationRegion2D' ? '#8ef5c4' : it.node.type === 'TouchScreenButton' ? '#a8d5ff' : colorToCss(it.node.color, 0.8);
          ctx.fillStyle = it.node.type === 'NavigationRegion2D' ? 'rgba(142,245,196,0.16)' : it.node.type === 'TouchScreenButton' ? 'rgba(168,213,255,0.2)' : colorToCss(it.node.color, 0.55);
          ctx.fill();
          ctx.strokeStyle = isSel ? '#ffb84d' : col;
          ctx.lineWidth = isSel ? 2.5 : 1.5;
          ctx.stroke();
        } else if (UI_2D_TYPES.has(it.node.type)) {
          const w = Math.max(96, Math.abs(it.sx) * 140 * cam.zoom);
          const hh = Math.max(30, Math.abs(it.sy) * 44 * cam.zoom);
          const isBtn = /Button/.test(it.node.type);
          ctx.fillStyle = isBtn ? 'rgba(66,115,196,0.88)' : 'rgba(34,40,52,0.86)';
          ctx.strokeStyle = isSel ? '#ffb84d' : (isBtn ? '#79b2ff' : '#8aa2c8');
          ctx.lineWidth = isSel ? 2.5 : 1.5;
          ctx.beginPath();
          if (ctx.roundRect) ctx.roundRect(-w * 0.5, -hh * 0.5, w, hh, 5);
          else ctx.rect(-w * 0.5, -hh * 0.5, w, hh);
          ctx.fill();
          ctx.stroke();
          ctx.fillStyle = '#edf3ff';
          ctx.font = '600 11px system-ui, sans-serif';
          ctx.textAlign = 'center';
          ctx.textBaseline = 'middle';
          const lbl = it.node.text || it.node.name || it.node.type;
          ctx.fillText(lbl.slice(0, 18), 0, 0);
        } else {
          const isPhys = it.node.type === 'StaticBody2D' || it.node.type === 'OneWayPlatform2D' || it.node.type === 'RigidBody2D' || it.node.type === 'CharacterBody2D' || it.node.type === 'AnimatableBody2D' || it.node.type === 'SpringPlatform2D' || it.node.type === 'Joint2D' || it.node.type === 'PinJoint2D' || it.node.type === 'DampedSpringJoint2D' || it.node.type === 'GrooveJoint2D';
          const isParticles = it.node.type === 'CPUParticles2D';
          const isNav = it.node.type === 'NavigationAgent2D' || it.node.type === 'NavigationObstacle2D' || it.node.type === 'NavigationLink2D';
          const r = 10;
          ctx.strokeStyle = isSel ? '#ffb84d' : (isPhys ? '#9fe6a9' : isParticles ? '#ffb8e0' : isNav ? '#8ef5c4' : '#7cb6ff');
          ctx.lineWidth = isSel ? 2.5 : 1.75;
          ctx.beginPath();
          ctx.moveTo(-r, 0); ctx.lineTo(r, 0);
          ctx.moveTo(0, -r); ctx.lineTo(0, r);
          ctx.stroke();
          ctx.beginPath();
          ctx.arc(0, 0, isSel ? 6 : 4, 0, Math.PI * 2);
          ctx.stroke();
        }
        ctx.restore();

        ctx.font = (isSel ? '600 ' : '') + '11px system-ui, -apple-system, sans-serif';
        ctx.textAlign = 'center';
        ctx.textBaseline = 'bottom';
        const hasBox = it.node.type === 'Sprite2D' || it.node.type === 'CollisionShape2D' || it.node.type === 'Area2D';
        const labelOffset = hasBox ? Math.abs(it.sy) * PPU * cam.zoom * 0.5 + 6 : 14;
        ctx.fillStyle = isSel ? '#ffd180' : '#d5dce8';
        ctx.fillText(it.node.name || it.node.type, sx, sy - labelOffset);
      }

      if (selItem) drawGizmo(selItem);

      info.textContent = `2D Workspace · ${tool.toUpperCase()} · ${items.length} node${items.length === 1 ? '' : 's'} · ${Math.round(cam.zoom * 100)}%`;
      ctx.restore();
    }

    function schedule() {
      if (!rafPending) {
        rafPending = true;
        requestAnimationFrame(render);
      }
    }

    function localCoords(e) {
      const r = canvas.getBoundingClientRect();
      return [e.clientX - r.left, e.clientY - r.top];
    }

    function getPinchMetrics() {
      const arr = Array.from(pointers.values());
      const a = arr[0], b = arr[1];
      return {
        dist: Math.max(1, Math.hypot(b.x - a.x, b.y - a.y)),
        midX: (a.x + b.x) * 0.5,
        midY: (a.y + b.y) * 0.5,
      };
    }

    function startGizmoDrag(item, kind, sx, sy) {
      const [ox, oy] = worldToScreen(item.wx, item.wy);
      const pos = (item.node.position || [0, 0, 0]).slice();
      const rot = (item.node.rotation || [0, 0, 0]).slice();
      const scl = (item.node.scale || [1, 1, 1]).slice();
      gizmoDrag = {
        id: item.node.id,
        kind,
        startWorld: screenToWorld(sx, sy),
        startScreen: [sx, sy],
        originScreen: [ox, oy],
        startAngle: Math.atan2(-(sy - oy), sx - ox),
        origPos: pos, curPos: pos.slice(),
        origRot: rot, curRot: rot.slice(),
        origScale: scl, curScale: scl.slice(),
        parentRot: item.parentRot || 0,
        moved: false,
      };
    }

    canvas.addEventListener('contextmenu', (e) => e.preventDefault());

    canvas.addEventListener('pointerdown', (e) => {
      canvas.focus({ preventScroll: true });
      try { canvas.setPointerCapture(e.pointerId); } catch (_) { /* ignore */ }
      const [x, y] = localCoords(e);
      pointers.set(e.pointerId, { x, y, startX: x, startY: y });

      if (pointers.size === 2) {
        gizmoDrag = null;
        panDrag = null;
        touchedMulti = true;
        pinchState = getPinchMetrics();
        return;
      }
      if (pointers.size > 2) return;

      touchedMulti = false;
      const isPanBtn = e.button === 1 || e.button === 2;
      if (!isPanBtn) {
        const items = get2DItems();
        const selId = getSelection();
        const selItem = items.find((it) => it.node.id === selId) || null;
        const handle = hitGizmoHandle(x, y, selItem);
        if (handle) {
          startGizmoDrag(selItem, handle, x, y);
          panDrag = null;
          return;
        }
        const hit = hitTestNode(x, y);
        if (hit && hit.node.id === selId && tool !== 'select') {
          startGizmoDrag(hit, tool === 'rotate' ? 'rotate' : tool === 'scale' ? 'scale-xy' : 'move-xy', x, y);
          panDrag = null;
          return;
        }
        panDrag = {
          startX: x, startY: y,
          origCamX: cam.x, origCamY: cam.y,
          moved: false,
          hitId: hit ? hit.node.id : 0,
        };
      } else {
        panDrag = {
          startX: x, startY: y,
          origCamX: cam.x, origCamY: cam.y,
          moved: false,
          hitId: -1,
        };
      }
    });

    canvas.addEventListener('pointermove', (e) => {
      const p = pointers.get(e.pointerId);
      if (!p) return;
      const [x, y] = localCoords(e);
      p.x = x; p.y = y;

      if (pointers.size >= 2) {
        const cur = getPinchMetrics();
        if (pinchState) {
          const dx = cur.midX - pinchState.midX;
          const dy = cur.midY - pinchState.midY;
          cam.x -= dx / (PPU * cam.zoom);
          cam.y += dy / (PPU * cam.zoom);
          const factor = cur.dist / pinchState.dist;
          if (Math.abs(factor - 1) > 0.001) zoomAt(cur.midX, cur.midY, factor);
          else schedule();
        }
        pinchState = cur;
        return;
      }

      if (gizmoDrag) {
        if (!gizmoDrag.moved && Math.hypot(x - p.startX, y - p.startY) > 2) gizmoDrag.moved = true;
        if (!gizmoDrag.moved) return;

        if (gizmoDrag.kind.startsWith('move')) {
          const w = screenToWorld(x, y);
          let dx = w[0] - gizmoDrag.startWorld[0];
          let dy = w[1] - gizmoDrag.startWorld[1];
          if (gizmoDrag.kind === 'move-x') dy = 0;
          if (gizmoDrag.kind === 'move-y') dx = 0;
          const pr = -gizmoDrag.parentRot;
          const ldx = dx * Math.cos(pr) - dy * Math.sin(pr);
          const ldy = dx * Math.sin(pr) + dy * Math.cos(pr);
          let nx = gizmoDrag.origPos[0] + ldx;
          let ny = gizmoDrag.origPos[1] + ldy;
          if (snap) {
            nx = Math.round(nx / 0.5) * 0.5;
            ny = Math.round(ny / 0.5) * 0.5;
          }
          gizmoDrag.curPos = [round3(nx), round3(ny), gizmoDrag.origPos[2] || 0];
        } else if (gizmoDrag.kind === 'rotate') {
          const ang = Math.atan2(-(y - gizmoDrag.originScreen[1]), x - gizmoDrag.originScreen[0]);
          let deltaDeg = (ang - gizmoDrag.startAngle) * 180 / Math.PI;
          let rz = gizmoDrag.origRot[2] + deltaDeg;
          if (snap) rz = Math.round(rz / 15) * 15;
          gizmoDrag.curRot = [gizmoDrag.origRot[0] || 0, gizmoDrag.origRot[1] || 0, round3(rz)];
        } else if (gizmoDrag.kind.startsWith('scale')) {
          const dx = (x - gizmoDrag.startScreen[0]) / 60;
          const dy = -(y - gizmoDrag.startScreen[1]) / 60;
          let sx = gizmoDrag.origScale[0];
          let sy = gizmoDrag.origScale[1];
          if (gizmoDrag.kind === 'scale-x') sx += dx;
          else if (gizmoDrag.kind === 'scale-y') sy += dy;
          else { const d = (dx + dy) * 0.5; sx += d; sy += d; }
          if (snap) {
            sx = Math.round(sx / 0.25) * 0.25;
            sy = Math.round(sy / 0.25) * 0.25;
          }
          gizmoDrag.curScale = [round3(Math.max(0.05, sx)), round3(Math.max(0.05, sy)), gizmoDrag.origScale[2] || 1];
        }
        schedule();
        return;
      }

      if (panDrag) {
        const dx = x - panDrag.startX;
        const dy = y - panDrag.startY;
        if (!panDrag.moved && Math.hypot(dx, dy) > 5) panDrag.moved = true;
        if (panDrag.moved) {
          cam.x = panDrag.origCamX - dx / (PPU * cam.zoom);
          cam.y = panDrag.origCamY + dy / (PPU * cam.zoom);
          schedule();
        }
      }
    });

    function endPointer(e) {
      const p = pointers.get(e.pointerId);
      pointers.delete(e.pointerId);
      if (pointers.size < 2) pinchState = null;

      if (pointers.size === 0) {
        if (gizmoDrag) {
          if (gizmoDrag.moved) {
            onTransform(gizmoDrag.id, {
              position: gizmoDrag.curPos,
              rotation: gizmoDrag.curRot,
              scale: gizmoDrag.curScale,
            });
          }
          gizmoDrag = null;
        } else if (panDrag) {
          if (!panDrag.moved && !touchedMulti && panDrag.hitId >= 0) {
            onSelect(panDrag.hitId);
          }
          panDrag = null;
        }
        touchedMulti = false;
        schedule();
      } else if (pointers.size === 1 && touchedMulti) {
        const rem = Array.from(pointers.values())[0];
        panDrag = { startX: rem.x, startY: rem.y, origCamX: cam.x, origCamY: cam.y, moved: true, hitId: -1 };
      }
      if (p) {
        try { canvas.releasePointerCapture(e.pointerId); } catch (_) { /* ignore */ }
      }
    }

    canvas.addEventListener('pointerup', endPointer);
    canvas.addEventListener('pointercancel', endPointer);

    canvas.addEventListener('wheel', (e) => {
      e.preventDefault();
      const [x, y] = localCoords(e);
      zoomAt(x, y, Math.exp(-e.deltaY * 0.0014));
    }, { passive: false });

    let ro = null;
    if (typeof ResizeObserver !== 'undefined') {
      ro = new ResizeObserver(() => schedule());
      ro.observe(stage);
    }

    schedule();
    return {
      render,
      schedule,
      resetView,
      setTool,
      setSnap,
      setShowGrid(v) {
        cam.showGrid = !!v;
        btnGrid.classList.toggle('on', cam.showGrid);
        schedule();
      },
      destroy() {
        if (ro) ro.disconnect();
      },
    };
  }

  global.FM2DEditor = { create };
})(typeof window !== 'undefined' ? window : globalThis);
